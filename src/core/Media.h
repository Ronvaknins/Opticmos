#pragma once

// Media types that flow between sources, the preview path and recorders.
// Frames are immutable once published and shared by reference, so one captured
// frame can feed the preview and several recorders without copies.

#include "core/FfmpegUtil.h"

#include <cstdint>
#include <memory>
#include <string>

namespace opticmos {

// Timestamps are microseconds on the source's own monotonic clock.
using TimeUs = int64_t;

struct Rational {
    int num = 0;
    int den = 1;

    bool valid() const { return num > 0 && den > 0; }
    double toDouble() const { return den ? static_cast<double>(num) / den : 0.0; }
    AVRational toAV() const { return AVRational{num, den}; }
    bool operator==(const Rational&) const = default;
};

enum class FieldOrder { Progressive, TopFieldFirst, BottomFieldFirst };

struct VideoFormat {
    int width = 0;
    int height = 0;
    AVPixelFormat pixelFormat = AV_PIX_FMT_NONE;
    Rational frameRate;
    FieldOrder fieldOrder = FieldOrder::Progressive;
    AVColorSpace colorSpace = AVCOL_SPC_BT709;

    bool valid() const { return width > 0 && height > 0 && pixelFormat != AV_PIX_FMT_NONE && frameRate.valid(); }
    bool interlaced() const { return fieldOrder != FieldOrder::Progressive; }
    bool operator==(const VideoFormat&) const = default;

    // "1920x1080i50", "3840x2160p59.94"
    std::string shortName() const;
    // shortName() plus pixel format.
    std::string describe() const;
    // Frame duration in microseconds (rounded).
    TimeUs frameDurationUs() const;
};

struct AudioFormat {
    int sampleRate = 0;
    int channels = 0;
    AVSampleFormat sampleFormat = AV_SAMPLE_FMT_NONE;

    bool valid() const { return sampleRate > 0 && channels > 0 && sampleFormat != AV_SAMPLE_FMT_NONE; }
    bool operator==(const AudioFormat&) const = default;
};

struct VideoFrame {
    FramePtr frame;         // Owns pixel data; format matches `format`.
    VideoFormat format;
    TimeUs pts = 0;
    std::string timecode;   // Embedded source timecode ("HH:MM:SS:FF"), if any.
    bool noSignal = false;  // Source reports no input; content is filler (black).
};

struct AudioFrame {
    FramePtr frame;         // nb_samples, format, ch_layout and sample_rate set.
    AudioFormat format;
    TimeUs pts = 0;
};

using VideoFramePtr = std::shared_ptr<const VideoFrame>;
using AudioFramePtr = std::shared_ptr<const AudioFrame>;

// Recycles fixed-size picture buffers so steady-state capture does not hit the
// allocator (large allocations on Windows fault in fresh pages every time).
class PictureBufferPool {
public:
    PictureBufferPool() = default;
    PictureBufferPool(const PictureBufferPool&) = delete;
    PictureBufferPool& operator=(const PictureBufferPool&) = delete;
    ~PictureBufferPool();

    // Returns a frame with buffers for the given geometry (64-byte aligned
    // rows), or nullptr on allocation failure.
    FramePtr allocate(AVPixelFormat format, int width, int height);

private:
    void reset(AVPixelFormat format, int width, int height);

    AVBufferPool* pool_ = nullptr;
    AVPixelFormat format_ = AV_PIX_FMT_NONE;
    int width_ = 0;
    int height_ = 0;
    int bufferSize_ = 0;
};

// Returns "HH:MM:SS:FF" (";" before frames for drop-frame rates) for the given
// frame count at `rate`, via libavutil's timecode implementation.
std::string makeTimecode(Rational rate, int64_t frameNumber, bool dropFrame);
bool isDropFrameRate(Rational rate);

} // namespace opticmos
