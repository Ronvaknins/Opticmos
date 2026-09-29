#pragma once

#include "core/Media.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace opticmos {

// Small planar YUV 4:2:0 image for the UI. The GPU converts it to RGB in a
// shader, so only a fraction of the source bandwidth ever reaches the GUI.
struct PreviewImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> y;  // stride = width
    std::vector<uint8_t> u;  // stride = width / 2
    std::vector<uint8_t> v;
    AVColorSpace colorSpace = AVCOL_SPC_BT709;
    bool noSignal = false;
    uint64_t sequence = 0;
};

using PreviewImagePtr = std::shared_ptr<const PreviewImage>;

// Downscales frames for display on its own low-priority thread. Capture
// threads only swap a pointer, so a slow or hidden preview can never delay
// capture or recording. Sources faster than maxFps are decimated by a whole
// factor (every 2nd frame of 50p, ...) so motion stays evenly spaced.
class PreviewGenerator {
public:
    PreviewGenerator(int maxWidth = 640, int maxFps = 30);
    ~PreviewGenerator();

    void start();
    void stop();
    void submit(const VideoFramePtr& frame);
    PreviewImagePtr latest() const;
    void clear();

private:
    void run();
    PreviewImagePtr convert(const VideoFrame& frame);

    const int maxWidth_;
    const int maxFps_;
    std::thread thread_;
    std::atomic<bool> stop_{true};
    std::mutex mutex_;
    std::condition_variable cv_;
    VideoFramePtr pending_;
    uint64_t submitted_ = 0;
    mutable std::mutex latestMutex_;
    PreviewImagePtr latest_;
    uint64_t sequence_ = 0;

    SwsPtr sws_;
    int swsSrcW_ = 0, swsSrcH_ = 0, swsDstW_ = 0, swsDstH_ = 0;
    AVPixelFormat swsSrcFmt_ = AV_PIX_FMT_NONE;
};

} // namespace opticmos
