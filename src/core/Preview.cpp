#include "core/Preview.h"

#include "core/Platform.h"

#include <chrono>
#include <cmath>

namespace opticmos {

PreviewGenerator::PreviewGenerator(int maxWidth, int maxFps) : maxWidth_(maxWidth), maxFps_(maxFps) {}

PreviewGenerator::~PreviewGenerator() { stop(); }

void PreviewGenerator::start() {
    if (!stop_.exchange(false)) return;
    thread_ = std::thread([this] { run(); });
}

void PreviewGenerator::stop() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
        pending_.reset();
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void PreviewGenerator::submit(const VideoFramePtr& frame) {
    {
        std::lock_guard lock(mutex_);
        if (stop_) return;
        // Keep every Nth frame: dropping by time instead (whatever arrived
        // after 1/maxFps) gives an uneven 2-1-2-1 cadence that reads as judder.
        const double fps = frame->format.frameRate.toDouble();
        const auto every = static_cast<uint64_t>(std::max(1.0, std::ceil(fps / std::max(1, maxFps_) - 0.01)));
        if (submitted_++ % every != 0) return;
        pending_ = frame;  // A frame not converted yet is simply replaced.
    }
    cv_.notify_one();
}

PreviewImagePtr PreviewGenerator::latest() const {
    std::lock_guard lock(latestMutex_);
    return latest_;
}

void PreviewGenerator::clear() {
    std::lock_guard lock(latestMutex_);
    latest_.reset();
}

void PreviewGenerator::run() {
    platform::configureCurrentThread("opticmos-preview", platform::ThreadRole::Preview);
    // Safety cap only (e.g. variable frame rate input); decimation in submit()
    // already keeps the regular rate at or below maxFps.
    const auto interval = std::chrono::microseconds(1'000'000 * 2 / (3 * std::max(1, maxFps_)));
    auto next = std::chrono::steady_clock::now();

    while (true) {
        VideoFramePtr frame;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [&] { return stop_ || pending_; });
            if (stop_) break;
        }
        // Rate limit; frames arriving meanwhile replace the pending one.
        std::this_thread::sleep_until(next);
        {
            std::lock_guard lock(mutex_);
            if (stop_) break;
            frame = std::move(pending_);
        }
        if (!frame) continue;
        next = std::chrono::steady_clock::now() + interval;
        if (auto img = convert(*frame)) {
            std::lock_guard lock(latestMutex_);
            latest_ = std::move(img);
        }
    }
    sws_.reset();
}

PreviewImagePtr PreviewGenerator::convert(const VideoFrame& in) {
    const AVFrame* src = in.frame.get();
    if (!src || src->width <= 0 || src->height <= 0) return nullptr;

    const int dstW = std::min(maxWidth_, src->width) & ~1;
    int dstH = static_cast<int>(static_cast<int64_t>(dstW) * src->height / src->width);
    dstH = std::max(2, dstH & ~1);

    const auto srcFmt = static_cast<AVPixelFormat>(src->format);
    if (!sws_ || swsSrcW_ != src->width || swsSrcH_ != src->height || swsSrcFmt_ != srcFmt || swsDstW_ != dstW ||
        swsDstH_ != dstH) {
        sws_.reset(sws_getContext(src->width, src->height, srcFmt, dstW, dstH, AV_PIX_FMT_YUV420P, SWS_AREA, nullptr,
                                  nullptr, nullptr));
        if (!sws_) return nullptr;
        swsSrcW_ = src->width;
        swsSrcH_ = src->height;
        swsSrcFmt_ = srcFmt;
        swsDstW_ = dstW;
        swsDstH_ = dstH;
    }

    auto img = std::make_shared<PreviewImage>();
    img->width = dstW;
    img->height = dstH;
    img->y.resize(static_cast<size_t>(dstW) * dstH);
    img->u.resize(static_cast<size_t>(dstW / 2) * (dstH / 2));
    img->v.resize(img->u.size());
    uint8_t* dst[4] = {img->y.data(), img->u.data(), img->v.data(), nullptr};
    int dstStride[4] = {dstW, dstW / 2, dstW / 2, 0};
    sws_scale(sws_.get(), src->data, src->linesize, 0, src->height, dst, dstStride);

    img->colorSpace = in.format.colorSpace;
    img->noSignal = in.noSignal;
    img->sequence = ++sequence_;
    return img;
}

} // namespace opticmos
