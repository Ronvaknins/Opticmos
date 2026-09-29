#include "core/sources/StreamSource.h"

#include "core/Log.h"
#include "core/Platform.h"

extern "C" {
#include <libavutil/hwcontext.h>
}

#include <algorithm>

namespace opticmos {

namespace {

using steady = std::chrono::steady_clock;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(steady::now().time_since_epoch()).count();
}

// Removes "user:password@" so credentials never reach logs or the UI.
std::string redactUrl(const std::string& url) {
    auto scheme = url.find("://");
    if (scheme == std::string::npos) return url;
    auto at = url.find('@', scheme + 3);
    auto slash = url.find('/', scheme + 3);
    if (at == std::string::npos || (slash != std::string::npos && at > slash)) return url;
    return url.substr(0, scheme + 3) + "***@" + url.substr(at + 1);
}

std::string schemeOf(const std::string& url) {
    auto pos = url.find("://");
    if (pos == std::string::npos) return "file";
    std::string s = url.substr(0, pos);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace

struct StreamSource::Session {
    AVFormatContext* fmt = nullptr;
    CodecContextPtr vdec;
    CodecContextPtr adec;
    int vIndex = -1;
    int aIndex = -1;
    BufferRefPtr hwDevice;
    AVPixelFormat hwPixFmt = AV_PIX_FMT_NONE;
    bool paceToRealtime = false;
    bool announced = false;

    bool haveOffset = false;
    TimeUs offsetUs = 0;
    TimeUs firstOutUs = 0;
    steady::time_point wallStart;

    ~Session() {
        vdec.reset();
        adec.reset();
        avformat_close_input(&fmt);
    }
};

StreamSource::StreamSource(const SourceConfig& config) : config_(config) {}

StreamSource::~StreamSource() { stop(); }

std::string StreamSource::description() const { return redactUrl(config_.url); }

bool StreamSource::start(SourceSink* sink) {
    stop();
    sink_ = sink;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void StreamSource::stop() {
    {
        std::lock_guard lock(waitMutex_);
        stop_ = true;
    }
    waitCv_.notify_all();
    if (!thread_.joinable()) return;
    thread_.join();
    if (sink_) sink_->onSourceState(SourceState::Stopped, {});
    sink_ = nullptr;
}

int StreamSource::interruptCallback(void* opaque) {
    auto* self = static_cast<StreamSource*>(opaque);
    if (self->stop_) return 1;
    const int64_t deadline = self->ioDeadlineMs_.load();
    return deadline > 0 && nowMs() > deadline ? 1 : 0;
}

bool StreamSource::waitForRetry(std::chrono::milliseconds delay) {
    std::unique_lock lock(waitMutex_);
    return !waitCv_.wait_for(lock, delay, [this] { return stop_.load(); });
}

void StreamSource::run() {
    platform::configureCurrentThread("opticmos-stream", platform::ThreadRole::Capture);
    int attempt = 0;
    sink_->onSourceState(SourceState::Starting, "Connecting to " + description());

    while (!stop_) {
        Session session;
        lastError_ = "Connection lost";
        if (openSession(session)) {
            attempt = 0;
            readLoop(session);
        }
        if (stop_) break;

        // Transient by nature (network, remote encoder restarts): keep retrying,
        // backing off progressively up to 5x the configured delay.
        const int delay = config_.reconnectDelayMs * std::min(++attempt, 5);
        sink_->onSourceState(SourceState::Reconnecting,
                             std::format("{} - retrying in {:.0f} s", lastError_, delay / 1000.0));
        if (!waitForRetry(std::chrono::milliseconds(delay))) break;
    }
}

static AVPixelFormat selectHwFormat(AVCodecContext* ctx, const AVPixelFormat* fmts) {
    auto hwFmt = static_cast<AVPixelFormat>(reinterpret_cast<intptr_t>(ctx->opaque));
    for (const AVPixelFormat* p = fmts; *p != AV_PIX_FMT_NONE; ++p)
        if (*p == hwFmt) return *p;
    // Hardware path refused (unsupported profile, e.g. 4:2:2): fall back to software.
    for (const AVPixelFormat* p = fmts; *p != AV_PIX_FMT_NONE; ++p) {
        const AVPixFmtDescriptor* d = av_pix_fmt_desc_get(*p);
        if (d && !(d->flags & AV_PIX_FMT_FLAG_HWACCEL)) {
            logInfo("stream", "Hardware decoding unavailable for this stream, using software ({})", pixFmtName(*p));
            return *p;
        }
    }
    return AV_PIX_FMT_NONE;
}

bool StreamSource::openSession(Session& s) {
    const std::string scheme = schemeOf(config_.url);
    s.fmt = avformat_alloc_context();
    if (!s.fmt) return false;
    s.fmt->interrupt_callback = AVIOInterruptCB{&StreamSource::interruptCallback, this};
    s.fmt->probesize = 5'000'000;
    s.fmt->max_analyze_duration = 3'000'000;

    AvDict opts;
    const int64_t timeoutUs = static_cast<int64_t>(config_.timeoutMs) * 1000;
    if (scheme == "rtsp" || scheme == "rtsps") {
        opts.set("rtsp_transport", config_.rtspTransport.empty() ? std::string("tcp") : config_.rtspTransport);
        opts.set("timeout", timeoutUs);
    } else if (scheme == "udp" || scheme == "rtp") {
        opts.set("overrun_nonfatal", 1);
        opts.set("fifo_size", 278876);  // ~50 MB of 188-byte TS packets
        opts.set("buffer_size", 8 * 1024 * 1024);
    } else if (scheme == "http" || scheme == "https") {
        opts.set("reconnect", 1);
        opts.set("reconnect_streamed", 1);
        opts.set("rw_timeout", timeoutUs);
    }

    // Connecting can legitimately take longer than the steady-state timeout.
    ioDeadlineMs_ = nowMs() + std::max(config_.timeoutMs * 2, 10000);
    int ret = avformat_open_input(&s.fmt, config_.url.c_str(), nullptr, opts.ptr());
    if (ret < 0) {
        logWarn("stream", "Cannot open {}: {}", description(), averror(ret));
        lastError_ = "Cannot open stream: " + averror(ret);
        return false;
    }
    ret = avformat_find_stream_info(s.fmt, nullptr);
    if (ret < 0) {
        logWarn("stream", "No stream info from {}: {}", description(), averror(ret));
        lastError_ = "No stream information: " + averror(ret);
        return false;
    }

    const AVCodec* vcodec = nullptr;
    const AVCodec* acodec = nullptr;
    s.vIndex = av_find_best_stream(s.fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &vcodec, 0);
    s.aIndex = av_find_best_stream(s.fmt, AVMEDIA_TYPE_AUDIO, -1, s.vIndex, &acodec, 0);
    if (s.vIndex < 0 || !vcodec) {
        logWarn("stream", "{} has no decodable video stream", description());
        lastError_ = "No video stream found";
        return false;
    }
    for (unsigned i = 0; i < s.fmt->nb_streams; ++i)
        if (static_cast<int>(i) != s.vIndex && static_cast<int>(i) != s.aIndex) s.fmt->streams[i]->discard = AVDISCARD_ALL;

    // Video decoder, preferring D3D11VA.
    AVStream* vst = s.fmt->streams[s.vIndex];
    s.vdec.reset(avcodec_alloc_context3(vcodec));
    avcodec_parameters_to_context(s.vdec.get(), vst->codecpar);
    s.vdec->pkt_timebase = vst->time_base;
#ifdef _WIN32
    if (config_.hardwareDecode) {
        for (int i = 0;; ++i) {
            const AVCodecHWConfig* hc = avcodec_get_hw_config(vcodec, i);
            if (!hc) break;
            if ((hc->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && hc->device_type == AV_HWDEVICE_TYPE_D3D11VA) {
                s.hwPixFmt = hc->pix_fmt;
                break;
            }
        }
        AVBufferRef* dev = nullptr;
        if (s.hwPixFmt != AV_PIX_FMT_NONE && av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0) >= 0) {
            s.hwDevice.reset(dev);
            s.vdec->hw_device_ctx = av_buffer_ref(dev);
            s.vdec->opaque = reinterpret_cast<void*>(static_cast<intptr_t>(s.hwPixFmt));
            s.vdec->get_format = selectHwFormat;
        } else {
            s.hwPixFmt = AV_PIX_FMT_NONE;
        }
    }
#endif
    if (s.hwPixFmt == AV_PIX_FMT_NONE) s.vdec->thread_count = 0;  // auto
    ret = avcodec_open2(s.vdec.get(), vcodec, nullptr);
    if (ret < 0) {
        logWarn("stream", "Cannot open {} decoder: {}", vcodec->name, averror(ret));
        lastError_ = std::string("Cannot decode ") + vcodec->name;
        return false;
    }

    if (s.aIndex >= 0 && acodec) {
        AVStream* ast = s.fmt->streams[s.aIndex];
        s.adec.reset(avcodec_alloc_context3(acodec));
        avcodec_parameters_to_context(s.adec.get(), ast->codecpar);
        s.adec->pkt_timebase = ast->time_base;
        if ((ret = avcodec_open2(s.adec.get(), acodec, nullptr)) < 0) {
            logWarn("stream", "Audio decoder {} failed ({}), continuing without audio", acodec->name, averror(ret));
            s.adec.reset();
            s.aIndex = -1;
        }
    }

    // Files (and other seekable inputs) would otherwise be read as fast as the
    // disk allows; play them back in real time and loop at the end.
    s.paceToRealtime = s.fmt->pb && (s.fmt->pb->seekable & AVIO_SEEKABLE_NORMAL) && scheme != "http" && scheme != "https";

    logInfo("stream", "Opened {} ({}): video {}{}, audio {}", description(), s.fmt->iformat->name, vcodec->name,
            s.hwPixFmt != AV_PIX_FMT_NONE ? " [D3D11VA]" : "", s.adec ? acodec->name : "none");
    return true;
}

TimeUs StreamSource::mapTimestamp(Session& s, int64_t ts, AVRational tb) {
    const auto now = steady::now();
    TimeUs raw = ts == AV_NOPTS_VALUE ? -1 : av_rescale_q(ts, tb, AVRational{1, 1000000});
    if (raw < 0 && lastOutputUs_ >= 0) raw = lastOutputUs_ - s.offsetUs;  // unknown: reuse last

    if (!s.haveOffset) {
        // Continue where the previous session ended, plus the wall time spent reconnecting.
        TimeUs base = 0;
        if (lastOutputUs_ >= 0)
            base = lastOutputUs_ + std::chrono::duration_cast<std::chrono::microseconds>(now - lastOutputWall_).count();
        s.offsetUs = base - std::max<TimeUs>(raw, 0);
        s.haveOffset = true;
        s.firstOutUs = base;
        s.wallStart = now;
    }

    TimeUs out = std::max<TimeUs>(raw, 0) + s.offsetUs;
    if (lastOutputUs_ >= 0) {
        const TimeUs delta = out - lastOutputUs_;
        if (delta < -1'000'000 || delta > 5'000'000) {
            logWarn("stream", "Timestamp discontinuity of {} ms in {}, rebasing", delta / 1000, description());
            s.offsetUs -= delta;
            out = lastOutputUs_;
        }
    }
    if (out > lastOutputUs_) {
        lastOutputUs_ = out;
        lastOutputWall_ = now;
    }

    if (s.paceToRealtime) {
        const auto due = s.wallStart + std::chrono::microseconds(out - s.firstOutUs);
        while (!stop_ && steady::now() < due) {
            ioDeadlineMs_ = nowMs() + config_.timeoutMs + 1000;
            std::this_thread::sleep_for(std::min<steady::duration>(due - steady::now(), std::chrono::milliseconds(50)));
        }
    }
    return out;
}

void StreamSource::emitVideo(Session& s, AVFrame* decoded) {
    FramePtr out;
    if (decoded->format == s.hwPixFmt && decoded->hw_frames_ctx) {
        auto* frames = reinterpret_cast<AVHWFramesContext*>(decoded->hw_frames_ctx->data);
        out = pool_.allocate(frames->sw_format, decoded->width, decoded->height);
        if (!out) return;
        int ret = av_hwframe_transfer_data(out.get(), decoded, 0);
        if (ret < 0) {
            logWarn("stream", "GPU frame download failed: {}", averror(ret));
            return;
        }
        av_frame_copy_props(out.get(), decoded);
    } else {
        out.reset(av_frame_clone(decoded));
        if (!out) return;
    }

    AVStream* st = s.fmt->streams[s.vIndex];
    auto vf = std::make_shared<VideoFrame>();
    vf->format.width = out->width;
    vf->format.height = out->height;
    vf->format.pixelFormat = static_cast<AVPixelFormat>(out->format);
    AVRational fr = av_guess_frame_rate(s.fmt, st, decoded);
    if (fr.num <= 0 || fr.den <= 0 || fr.num / fr.den > 240) fr = AVRational{25, 1};
    vf->format.frameRate = Rational{fr.num, fr.den};
    if (decoded->flags & AV_FRAME_FLAG_INTERLACED)
        vf->format.fieldOrder = (decoded->flags & AV_FRAME_FLAG_TOP_FIELD_FIRST) ? FieldOrder::TopFieldFirst
                                                                                 : FieldOrder::BottomFieldFirst;
    vf->format.colorSpace = decoded->colorspace != AVCOL_SPC_UNSPECIFIED ? decoded->colorspace
                            : out->height >= 720                         ? AVCOL_SPC_BT709
                                                                         : AVCOL_SPC_SMPTE170M;
    vf->pts = mapTimestamp(s, decoded->best_effort_timestamp, st->time_base);
    vf->frame = std::move(out);

    if (!s.announced) {
        s.announced = true;
        sink_->onSourceState(SourceState::Running,
                             std::format("{} {}{}", vf->format.shortName(), s.vdec->codec->name,
                                         s.hwPixFmt != AV_PIX_FMT_NONE ? " (GPU decode)" : ""));
    }
    sink_->onVideoFrame(std::move(vf));
}

void StreamSource::emitAudio(Session& s, AVFrame* decoded) {
    auto af = std::make_shared<AudioFrame>();
    af->frame.reset(av_frame_clone(decoded));
    if (!af->frame) return;
    af->format = AudioFormat{decoded->sample_rate, decoded->ch_layout.nb_channels,
                             static_cast<AVSampleFormat>(decoded->format)};
    af->pts = mapTimestamp(s, decoded->best_effort_timestamp, s.fmt->streams[s.aIndex]->time_base);
    sink_->onAudioFrame(std::move(af));
}

void StreamSource::readLoop(Session& s) {
    PacketPtr pkt = makePacket();
    FramePtr frame = makeFrame();
    int decodeErrors = 0;

    auto decode = [&](AVCodecContext* dec, const AVPacket* p, bool video) {
        int ret = avcodec_send_packet(dec, p);
        if (ret < 0 && ret != AVERROR(EAGAIN)) {
            if (++decodeErrors % 100 == 1) logWarn("stream", "Decode error ({}x): {}", decodeErrors, averror(ret));
            return;
        }
        while ((ret = avcodec_receive_frame(dec, frame.get())) >= 0) {
            if (video) emitVideo(s, frame.get());
            else emitAudio(s, frame.get());
            av_frame_unref(frame.get());
        }
    };

    while (!stop_) {
        ioDeadlineMs_ = nowMs() + config_.timeoutMs;
        int ret = av_read_frame(s.fmt, pkt.get());
        if (ret == AVERROR(EAGAIN)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        if (ret < 0) {
            if (stop_) break;
            if (ret == AVERROR_EOF) {
                logInfo("stream", "{}: end of stream", description());
                lastError_ = "End of stream";
            } else if (ret == AVERROR_EXIT) {
                logWarn("stream", "{}: no data for {} ms", description(), config_.timeoutMs);
                lastError_ = std::format("No data for {} s", config_.timeoutMs / 1000);
            } else {
                logWarn("stream", "{}: read error: {}", description(), averror(ret));
                lastError_ = "Read error: " + averror(ret);
            }
            break;
        }
        if (pkt->stream_index == s.vIndex) decode(s.vdec.get(), pkt.get(), true);
        else if (pkt->stream_index == s.aIndex && s.adec) decode(s.adec.get(), pkt.get(), false);
        av_packet_unref(pkt.get());
    }
    ioDeadlineMs_ = 0;
}

} // namespace opticmos
