#include "core/Media.h"

extern "C" {
#include <libavutil/timecode.h>
}

#include <cmath>
#include <format>

namespace opticmos {

std::string VideoFormat::shortName() const {
    if (!valid()) return "unknown";
    double fps = frameRate.toDouble();
    // Interlaced formats are conventionally named by field rate (1080i50).
    double shown = interlaced() ? fps * 2.0 : fps;
    std::string rate = std::fabs(shown - std::round(shown)) < 0.005 ? std::format("{}", static_cast<int>(std::round(shown)))
                                                                    : std::format("{:.2f}", shown);
    return std::format("{}x{}{}{}", width, height, interlaced() ? 'i' : 'p', rate);
}

std::string VideoFormat::describe() const {
    return std::format("{} {}", shortName(), pixFmtName(pixelFormat));
}

TimeUs VideoFormat::frameDurationUs() const {
    if (!frameRate.valid()) return 40000;
    return static_cast<TimeUs>(1000000LL * frameRate.den / frameRate.num);
}

PictureBufferPool::~PictureBufferPool() { av_buffer_pool_uninit(&pool_); }

void PictureBufferPool::reset(AVPixelFormat format, int width, int height) {
    av_buffer_pool_uninit(&pool_);  // Outstanding buffers stay valid until released.
    format_ = format;
    width_ = width;
    height_ = height;
    bufferSize_ = av_image_get_buffer_size(format, width, height, 64);
    if (bufferSize_ > 0) pool_ = av_buffer_pool_init(static_cast<size_t>(bufferSize_) + 64, nullptr);
}

FramePtr PictureBufferPool::allocate(AVPixelFormat format, int width, int height) {
    if (!pool_ || format != format_ || width != width_ || height != height_) reset(format, width, height);
    if (!pool_) return nullptr;

    FramePtr frame = makeFrame();
    if (!frame) return nullptr;
    frame->buf[0] = av_buffer_pool_get(pool_);
    if (!frame->buf[0]) return nullptr;
    int ret = av_image_fill_arrays(frame->data, frame->linesize, frame->buf[0]->data, format, width, height, 64);
    if (ret < 0) return nullptr;
    frame->format = format;
    frame->width = width;
    frame->height = height;
    return frame;
}

bool isDropFrameRate(Rational rate) {
    // 29.97 and 59.94 use drop-frame timecode by convention.
    return rate.den == 1001 && (rate.num == 30000 || rate.num == 60000);
}

std::string makeTimecode(Rational rate, int64_t frameNumber, bool dropFrame) {
    if (!rate.valid()) return "00:00:00:00";
    AVTimecode tc{};
    int flags = AV_TIMECODE_FLAG_24HOURSMAX | (dropFrame ? AV_TIMECODE_FLAG_DROPFRAME : 0);
    if (av_timecode_init(&tc, rate.toAV(), flags, 0, nullptr) < 0) {
        // Non-standard rate: fall back to non-drop at the rounded rate.
        if (av_timecode_init(&tc, AVRational{static_cast<int>(std::lround(rate.toDouble())), 1},
                             AV_TIMECODE_FLAG_24HOURSMAX, 0, nullptr) < 0)
            return "00:00:00:00";
    }
    char buf[AV_TIMECODE_STR_SIZE];
    av_timecode_make_string(&tc, buf, static_cast<int>(frameNumber % (static_cast<int64_t>(tc.fps) * 86400)));
    return buf;
}

} // namespace opticmos
