#pragma once

// Thin C++ conveniences over the FFmpeg C API: RAII owners, error strings and
// routing of FFmpeg's own log output into opticmos::Log.

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <memory>
#include <string>

namespace opticmos {

std::string averror(int err);

struct AVFrameFree {
    void operator()(AVFrame* f) const { av_frame_free(&f); }
};
struct AVPacketFree {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
};
struct AVCodecContextFree {
    void operator()(AVCodecContext* c) const { avcodec_free_context(&c); }
};
struct SwsFree {
    void operator()(SwsContext* s) const { sws_freeContext(s); }
};
struct SwrFree {
    void operator()(SwrContext* s) const { swr_free(&s); }
};
struct AVBufferRefFree {
    void operator()(AVBufferRef* b) const { av_buffer_unref(&b); }
};
struct AVDictionaryFree {
    void operator()(AVDictionary* d) const { av_dict_free(&d); }
};

using FramePtr = std::unique_ptr<AVFrame, AVFrameFree>;
using PacketPtr = std::unique_ptr<AVPacket, AVPacketFree>;
using CodecContextPtr = std::unique_ptr<AVCodecContext, AVCodecContextFree>;
using SwsPtr = std::unique_ptr<SwsContext, SwsFree>;
using SwrPtr = std::unique_ptr<SwrContext, SwrFree>;
using BufferRefPtr = std::unique_ptr<AVBufferRef, AVBufferRefFree>;

inline FramePtr makeFrame() { return FramePtr(av_frame_alloc()); }
inline PacketPtr makePacket() { return PacketPtr(av_packet_alloc()); }

// Owns an AVDictionary* and exposes the pointer-to-pointer FFmpeg APIs want.
class AvDict {
public:
    AvDict() = default;
    AvDict(const AvDict&) = delete;
    AvDict& operator=(const AvDict&) = delete;
    ~AvDict() { av_dict_free(&dict_); }
    void set(const char* key, const std::string& value) { av_dict_set(&dict_, key, value.c_str(), 0); }
    void set(const char* key, int64_t value) { av_dict_set_int(&dict_, key, value, 0); }
    AVDictionary** ptr() { return &dict_; }
    AVDictionary* get() const { return dict_; }
    // Keys FFmpeg did not consume after an open call, comma separated.
    std::string unusedKeys() const;

private:
    AVDictionary* dict_ = nullptr;
};

// Routes av_log output (warnings and above by default) into opticmos::Log.
void installFfmpegLogBridge();

std::string ffmpegVersionString();

inline const char* pixFmtName(AVPixelFormat f) {
    const char* n = av_get_pix_fmt_name(f);
    return n ? n : "none";
}

} // namespace opticmos
