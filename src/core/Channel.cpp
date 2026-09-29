#include "core/Channel.h"

#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"
#include "core/Platform.h"

#include <cmath>

namespace opticmos {

namespace {

constexpr int64_t kMinFreeBytesToStart = 2LL << 30;

int64_t steadyNowNs() { return std::chrono::steady_clock::now().time_since_epoch().count(); }

void atomicMax(std::atomic<float>& a, float v) {
    float cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}

template <class T>
void peaksInterleaved(const T* p, int samples, int channels, float scale, std::array<float, 16>& out) {
    const int metered = std::min(channels, 16);
    for (int i = 0; i < samples; ++i, p += channels)
        for (int c = 0; c < metered; ++c) out[c] = std::max(out[c], std::fabs(static_cast<float>(p[c])) * scale);
}

template <class T>
void peaksPlanar(uint8_t* const* planes, int samples, int channels, float scale, std::array<float, 16>& out) {
    for (int c = 0; c < std::min(channels, 16); ++c) {
        const T* p = reinterpret_cast<const T*>(planes[c]);
        for (int i = 0; i < samples; ++i) out[c] = std::max(out[c], std::fabs(static_cast<float>(p[i])) * scale);
    }
}

} // namespace

Channel::Channel(ChannelConfig config) : config_(std::move(config)) {}

Channel::~Channel() {
    stopRecording();
    stopInput();
    std::vector<std::shared_ptr<Recorder>> pending;
    {
        std::lock_guard lock(mutex_);
        pending = finishing_;
    }
    for (auto& r : pending) r->waitFinished();
}

ChannelConfig Channel::config() const {
    std::lock_guard lock(mutex_);
    return config_;
}

std::string Channel::id() const {
    std::lock_guard lock(mutex_);
    return config_.id;
}

std::string Channel::name() const {
    std::lock_guard lock(mutex_);
    return config_.name;
}

bool Channel::setConfig(const ChannelConfig& config) {
    std::unique_lock ctl(controlMutex_);
    if (isRecording()) return false;
    bool restart = false;
    {
        std::lock_guard lock(mutex_);
        restart = source_ && !(config_.source == config.source);
        config_ = config;
    }
    if (restart) {
        ctl.unlock();
        stopInput();
        startInput();
    }
    return true;
}

void Channel::startInput() {
    std::lock_guard ctl(controlMutex_);
    if (source_) return;
    const ChannelConfig cfg = config();
    source_ = createSource(cfg.source);
    if (!source_) {
        onSourceState(SourceState::Error, "This input type is not available in this build");
        return;
    }
    {
        std::lock_guard lock(infoMutex_);
        inputState_ = SourceState::Starting;
        inputMessage_ = "Starting...";
    }
    preview_.start();
    logInfo("channel", "[{}] Starting input: {}", cfg.name, source_->description());
    if (!source_->start(this)) logWarn("channel", "[{}] Input failed to start", cfg.name);
}

void Channel::stopInput() {
    std::unique_ptr<Source> src;
    {
        std::lock_guard ctl(controlMutex_);
        src = std::move(source_);
    }
    // Stop outside the lock: sources wait for in-flight callbacks, which take mutex_.
    if (src) src->stop();
    preview_.stop();
    preview_.clear();
    std::lock_guard lock(infoMutex_);
    inputState_ = SourceState::Stopped;
    inputMessage_.clear();
    lastFrameNs_ = 0;
}

bool Channel::inputRunning() const {
    std::lock_guard ctl(controlMutex_);
    return source_ != nullptr;
}

bool Channel::startRecording(std::string* error) {
    std::lock_guard ctl(controlMutex_);
    const ChannelConfig cfg = config();
    std::string err = FormatCatalog::validate(cfg);
    if (err.empty() && !source_) err = "The input is not running.";
    if (err.empty()) {
        std::lock_guard lock(infoMutex_);
        if (inputState_ == SourceState::Error) err = "Input error: " + inputMessage_;
    }
    if (err.empty()) {
        const int64_t freeBytes = platform::freeDiskBytes(utf8Path(cfg.output.directory));
        if (freeBytes >= 0 && freeBytes < kMinFreeBytesToStart)
            err = std::format("Only {:.1f} GB free on the output drive.", static_cast<double>(freeBytes) / (1 << 30));
    }
    if (!err.empty()) {
        logWarn("channel", "[{}] Cannot start recording: {}", cfg.name, err);
        if (error) *error = err;
        return false;
    }

    auto rec = std::make_shared<Recorder>(cfg);
    {
        std::lock_guard lock(mutex_);
        if (recorder_) return true;
        recorder_ = rec;
        lastRecorder_ = rec;
    }
    rec->start();
    logInfo("channel", "[{}] Recording started", cfg.name);
    return true;
}

void Channel::stopRecording() {
    std::lock_guard lock(mutex_);
    if (!recorder_) return;
    recorder_->requestStop();
    finishing_.push_back(std::move(recorder_));
    recorder_.reset();
    logInfo("channel", "[{}] Recording stopped, finalizing", config_.name);
}

bool Channel::isRecording() const {
    std::lock_guard lock(mutex_);
    return recorder_ != nullptr;
}

bool Channel::isFinalizing() const {
    std::lock_guard lock(mutex_);
    for (auto& r : finishing_)
        if (!r->finished()) return true;
    return false;
}

void Channel::reapRecorders() {
    std::lock_guard lock(mutex_);
    // A recorder that failed on its own (disk error, encoder error) is retired
    // so the channel returns to a startable state; its error stays visible.
    if (recorder_ && recorder_->stats().state == RecorderState::Failed) {
        recorder_->requestStop();
        finishing_.push_back(std::move(recorder_));
        recorder_.reset();
    }
    std::erase_if(finishing_, [](const std::shared_ptr<Recorder>& r) { return r->finished(); });
}

ChannelStatus Channel::status() {
    reapRecorders();
    ChannelStatus s;
    {
        std::lock_guard lock(infoMutex_);
        s.inputState = inputState_;
        s.inputMessage = inputMessage_;
        s.videoFormat = videoFormat_;
        s.timecode = timecode_;
        s.audioChannels = audioChannels_;

        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - fpsSince_).count();
        if (elapsed >= 1.0) {
            const int64_t frames = frameCount_;
            inputFps_ = static_cast<double>(frames - fpsFrames_) / elapsed;
            fpsFrames_ = frames;
            fpsSince_ = now;
        }
        s.inputFps = inputFps_;
    }
    const int64_t last = lastFrameNs_;
    s.msSinceLastFrame = last ? (steadyNowNs() - last) / 1'000'000 : -1;

    std::lock_guard lock(mutex_);
    if (recorder_) {
        s.recording = true;
        s.hasRecording = true;
        s.recorder = recorder_->stats();
    } else if (!finishing_.empty()) {
        s.finalizing = true;
        s.hasRecording = true;
        s.recorder = finishing_.back()->stats();
    } else if (lastRecorder_) {
        s.hasRecording = true;
        s.recorder = lastRecorder_->stats();
    }
    return s;
}

int Channel::takePeakLevels(std::array<float, 16>& peakDb) {
    int channels = 0;
    {
        std::lock_guard lock(infoMutex_);
        channels = std::min(audioChannels_, 16);
    }
    for (int c = 0; c < 16; ++c) {
        const float peak = peaks_[c].exchange(0.0f);
        peakDb[c] = peak > 1e-6f ? 20.0f * std::log10(peak) : -120.0f;
    }
    return channels;
}

void Channel::onVideoFrame(VideoFramePtr frame) {
    lastFrameNs_ = steadyNowNs();
    ++frameCount_;
    {
        std::lock_guard lock(infoMutex_);
        videoFormat_ = frame->format;
        timecode_ = frame->timecode;
        // Frames are the ground truth for signal presence.
        if (inputState_ != SourceState::Stopped && inputState_ != SourceState::Error) {
            const SourceState want = frame->noSignal ? SourceState::NoSignal : SourceState::Running;
            if (inputState_ != want) {
                inputState_ = want;
                if (want == SourceState::Running && inputMessage_.find("waiting") != std::string::npos)
                    inputMessage_.clear();
            }
        } else if (inputState_ == SourceState::Error) {
            inputState_ = frame->noSignal ? SourceState::NoSignal : SourceState::Running;
        }
    }
    preview_.submit(frame);

    std::shared_ptr<Recorder> rec;
    {
        std::lock_guard lock(mutex_);
        rec = recorder_;
    }
    if (rec) rec->pushVideo(frame);
}

void Channel::onAudioFrame(AudioFramePtr frame) {
    updateMeters(*frame);
    {
        std::lock_guard lock(infoMutex_);
        audioChannels_ = frame->format.channels;
    }
    std::shared_ptr<Recorder> rec;
    {
        std::lock_guard lock(mutex_);
        rec = recorder_;
    }
    if (rec) rec->pushAudio(frame);
}

void Channel::onSourceState(SourceState state, const std::string& message) {
    std::string name;
    {
        std::lock_guard lock(infoMutex_);
        if (inputState_ == state && inputMessage_ == message) return;
        inputState_ = state;
        inputMessage_ = message;
    }
    {
        std::lock_guard lock(mutex_);
        name = config_.name;
    }
    if (state == SourceState::Error) logWarn("channel", "[{}] Input error: {}", name, message);
    else logInfo("channel", "[{}] Input {}{}{}", name, toString(state), message.empty() ? "" : ": ", message);
}

void Channel::updateMeters(const AudioFrame& frame) {
    const AVFrame* f = frame.frame.get();
    const int ch = frame.format.channels;
    const int n = f->nb_samples;
    std::array<float, 16> peak{};
    switch (frame.format.sampleFormat) {
    case AV_SAMPLE_FMT_S32: peaksInterleaved(reinterpret_cast<const int32_t*>(f->data[0]), n, ch, 1.0f / 2147483648.0f, peak); break;
    case AV_SAMPLE_FMT_S16: peaksInterleaved(reinterpret_cast<const int16_t*>(f->data[0]), n, ch, 1.0f / 32768.0f, peak); break;
    case AV_SAMPLE_FMT_FLT: peaksInterleaved(reinterpret_cast<const float*>(f->data[0]), n, ch, 1.0f, peak); break;
    case AV_SAMPLE_FMT_S32P: peaksPlanar<int32_t>(f->extended_data, n, ch, 1.0f / 2147483648.0f, peak); break;
    case AV_SAMPLE_FMT_S16P: peaksPlanar<int16_t>(f->extended_data, n, ch, 1.0f / 32768.0f, peak); break;
    case AV_SAMPLE_FMT_FLTP: peaksPlanar<float>(f->extended_data, n, ch, 1.0f, peak); break;
    case AV_SAMPLE_FMT_DBLP: peaksPlanar<double>(f->extended_data, n, ch, 1.0f, peak); break;
    default: return;
    }
    for (int c = 0; c < std::min(ch, 16); ++c) atomicMax(peaks_[c], peak[c]);
}

} // namespace opticmos
