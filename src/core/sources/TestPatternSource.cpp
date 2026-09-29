#include "core/sources/TestPatternSource.h"

#include "core/Log.h"
#include "core/Platform.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <numbers>
#include <vector>

namespace opticmos {

namespace {

struct Yuv {
    uint8_t y, u, v;
};

// BT.709 limited-range 75% colour bars.
constexpr Yuv kBars[] = {
    {180, 128, 128}, // white
    {168, 44, 136},  // yellow
    {145, 147, 44},  // cyan
    {133, 63, 52},   // green
    {63, 193, 204},  // magenta
    {51, 109, 212},  // red
    {28, 212, 120},  // blue
};
constexpr Yuv kBlack{16, 128, 128};
constexpr Yuv kWhite{235, 128, 128};
constexpr Yuv kDarkGray{40, 128, 128};

// Segments a..g as bits 0..6.
constexpr uint8_t kSevenSeg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

void fillRect(uint8_t* data, int linesize, int width, int height, int x, int y, int w, int h, Yuv c) {
    x = std::max(0, x) & ~1;
    y = std::max(0, y);
    const int x1 = std::min(width, x + w);
    const int y1 = std::min(height, y + h);
    for (int row = y; row < y1; ++row) {
        uint8_t* p = data + static_cast<ptrdiff_t>(row) * linesize + x * 2;
        for (int px = x; px < x1; px += 2) {  // width is even, so px + 1 stays in range
            p[0] = c.u;
            p[1] = c.y;
            p[2] = c.v;
            p[3] = c.y;
            p += 4;
        }
    }
}

void drawDigit(uint8_t* d, int ls, int W, int H, int x, int y, int h, int digit, Yuv c) {
    const int w = h * 55 / 100;
    const int t = std::max(2, h / 9);
    const int half = h / 2;
    const uint8_t s = kSevenSeg[digit % 10];
    if (s & 0x01) fillRect(d, ls, W, H, x, y, w, t, c);                      // a
    if (s & 0x02) fillRect(d, ls, W, H, x + w - t, y, t, half, c);           // b
    if (s & 0x04) fillRect(d, ls, W, H, x + w - t, y + half, t, h - half, c); // c
    if (s & 0x08) fillRect(d, ls, W, H, x, y + h - t, w, t, c);              // d
    if (s & 0x10) fillRect(d, ls, W, H, x, y + half, t, h - half, c);        // e
    if (s & 0x20) fillRect(d, ls, W, H, x, y, t, half, c);                   // f
    if (s & 0x40) fillRect(d, ls, W, H, x, y + half - t / 2, w, t, c);       // g
}

} // namespace

TestPatternSource::TestPatternSource(const SourceConfig& config) : config_(config) {
    format_.width = std::max(64, config.width) & ~1;
    format_.height = std::max(64, config.height);
    format_.pixelFormat = AV_PIX_FMT_UYVY422;
    format_.frameRate = config.frameRate.valid() ? config.frameRate : Rational{25, 1};
    format_.fieldOrder = config.interlaced ? FieldOrder::TopFieldFirst : FieldOrder::Progressive;
    format_.colorSpace = format_.height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
    audioChannels_ = std::clamp(config.audioChannels, 1, 16);
}

TestPatternSource::~TestPatternSource() { stop(); }

std::string TestPatternSource::description() const { return "Test pattern " + format_.shortName(); }

bool TestPatternSource::start(SourceSink* sink) {
    stop();
    sink_ = sink;
    stop_ = false;
    thread_ = std::thread([this] { run(); });
    return true;
}

void TestPatternSource::stop() {
    stop_ = true;
    if (!thread_.joinable()) return;
    thread_.join();
    if (sink_) sink_->onSourceState(SourceState::Stopped, {});
    sink_ = nullptr;
}

void TestPatternSource::renderVideo(AVFrame* f, int64_t n) {
    const int W = format_.width, H = format_.height;
    uint8_t* d = f->data[0];
    const int ls = f->linesize[0];

    // Top two thirds: colour bars.
    const int barsH = H * 2 / 3;
    const int barW = (W + 6) / 7;
    for (int i = 0; i < 7; ++i) fillRect(d, ls, W, H, i * barW, 0, barW, barsH, kBars[i]);

    // Bottom third: dark background, sweep bar, sync flash and timecode.
    fillRect(d, ls, W, H, 0, barsH, W, H - barsH, kDarkGray);
    const int fpsInt = std::max(1, static_cast<int>(std::lround(format_.frameRate.toDouble())));
    const int stripH = H / 24;
    const int sweepX = static_cast<int>((n % (fpsInt * 2)) * W / (fpsInt * 2));
    fillRect(d, ls, W, H, 0, barsH, W, stripH, kBlack);
    fillRect(d, ls, W, H, sweepX, barsH, std::max(4, W / 96), stripH, kWhite);

    const bool flash = (n % fpsInt) == 0;
    const int boxS = H / 6;
    fillRect(d, ls, W, H, W - boxS - W / 20, barsH + stripH + (H - barsH - stripH - boxS) / 2, boxS, boxS,
             flash ? kWhite : kBlack);

    const std::string tc = makeTimecode(format_.frameRate, n, isDropFrameRate(format_.frameRate));
    const int digitH = H / 8;
    int x = W / 20;
    const int y = barsH + stripH + (H - barsH - stripH - digitH) / 2;
    for (char ch : tc) {
        if (ch >= '0' && ch <= '9') {
            drawDigit(d, ls, W, H, x, y, digitH, ch - '0', kWhite);
            x += digitH * 55 / 100 + digitH / 5;
        } else {
            const int dot = std::max(2, digitH / 9);
            fillRect(d, ls, W, H, x, y + digitH / 4, dot, dot, kWhite);
            fillRect(d, ls, W, H, x, y + digitH * 3 / 4 - dot, dot, dot, kWhite);
            x += dot + digitH / 5;
        }
    }
}

void TestPatternSource::renderAudio(AVFrame* f, int64_t firstSample, int64_t n) {
    const int fpsInt = std::max(1, static_cast<int>(std::lround(format_.frameRate.toDouble())));
    // -18 dBFS reference tone, lifted to -6 dBFS on the sync-flash frame.
    const double level = std::pow(10.0, ((n % fpsInt) == 0 ? -6.0 : -18.0) / 20.0);
    const double amp = level * 2147483647.0;
    auto* out = reinterpret_cast<int32_t*>(f->data[0]);
    for (int i = 0; i < f->nb_samples; ++i) {
        const double phase = 2.0 * std::numbers::pi * 1000.0 * static_cast<double>(firstSample + i) / 48000.0;
        const auto s = static_cast<int32_t>(amp * std::sin(phase));
        for (int c = 0; c < audioChannels_; ++c) *out++ = s;
    }
}

void TestPatternSource::run() {
    platform::configureCurrentThread("opticmos-testpattern", platform::ThreadRole::Capture);
    platform::HighResolutionTimer timerRes;
    using clock = std::chrono::steady_clock;

    const Rational fps = format_.frameRate;
    const auto frameDur = std::chrono::nanoseconds(1'000'000'000LL * fps.den / fps.num);
    auto start = clock::now();
    int64_t n = 0;

    logInfo("testpattern", "Started {} with {} audio channels", format_.shortName(), audioChannels_);
    if (sink_) sink_->onSourceState(SourceState::Running, description());

    AVChannelLayout layout{};
    av_channel_layout_default(&layout, audioChannels_);

    while (!stop_) {
        const auto due = start + frameDur * n;
        std::this_thread::sleep_until(due);
        if (stop_) break;

        // If we fell far behind (system stall), skip frames like real hardware would.
        const auto lag = clock::now() - due;
        if (lag > frameDur * 5) {
            const int64_t skip = lag / frameDur;
            logWarn("testpattern", "Generator stalled, skipping {} frames", skip);
            n += skip;
            continue;
        }

        const TimeUs pts = n * 1'000'000LL * fps.den / fps.num;

        auto video = std::make_shared<VideoFrame>();
        video->frame = pool_.allocate(format_.pixelFormat, format_.width, format_.height);
        if (video->frame) {
            video->frame->color_range = AVCOL_RANGE_MPEG;
            video->frame->colorspace = format_.colorSpace;
            renderVideo(video->frame.get(), n);
            video->format = format_;
            video->pts = pts;
            video->timecode = makeTimecode(fps, n, isDropFrameRate(fps));
            sink_->onVideoFrame(std::move(video));
        }

        // Distribute 48 kHz samples exactly across frames (1601/1602 cadence at 29.97).
        const int64_t s0 = n * 48000LL * fps.den / fps.num;
        const int64_t s1 = (n + 1) * 48000LL * fps.den / fps.num;
        auto audio = std::make_shared<AudioFrame>();
        audio->frame = makeFrame();
        AVFrame* af = audio->frame.get();
        af->format = AV_SAMPLE_FMT_S32;
        af->sample_rate = 48000;
        af->nb_samples = static_cast<int>(s1 - s0);
        av_channel_layout_copy(&af->ch_layout, &layout);
        if (av_frame_get_buffer(af, 0) >= 0) {
            renderAudio(af, s0, n);
            audio->format = AudioFormat{48000, audioChannels_, AV_SAMPLE_FMT_S32};
            audio->pts = s0 * 1'000'000LL / 48000;
            sink_->onAudioFrame(std::move(audio));
        }
        ++n;
    }
    av_channel_layout_uninit(&layout);
}

} // namespace opticmos
