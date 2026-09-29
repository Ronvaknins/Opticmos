#include "core/FfmpegUtil.h"

#include "core/Log.h"

#include <cstring>

namespace opticmos {

std::string averror(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    return buf;
}

std::string AvDict::unusedKeys() const {
    std::string out;
    const AVDictionaryEntry* e = nullptr;
    while ((e = av_dict_iterate(dict_, e))) {
        if (!out.empty()) out += ", ";
        out += e->key;
    }
    return out;
}

namespace {

void ffmpegLogCallback(void* avcl, int level, const char* fmt, va_list vl) {
    if (level > av_log_get_level()) return;

    // av_log can deliver a line in several calls; buffer until newline per thread.
    thread_local std::string pending;
    thread_local int printPrefix = 1;
    char line[1024];
    av_log_format_line2(avcl, level, fmt, vl, line, sizeof(line), &printPrefix);
    pending += line;
    if (pending.empty() || pending.back() != '\n') return;
    while (!pending.empty() && (pending.back() == '\n' || pending.back() == '\r')) pending.pop_back();

    LogLevel ol = LogLevel::Debug;
    if (level <= AV_LOG_ERROR) ol = LogLevel::Error;
    else if (level <= AV_LOG_WARNING) ol = LogLevel::Warn;
    else if (level <= AV_LOG_INFO) ol = LogLevel::Info;
    if (!pending.empty()) Log::write(ol, "ffmpeg", std::move(pending));
    pending.clear();
}

} // namespace

void installFfmpegLogBridge() {
    av_log_set_level(AV_LOG_WARNING);
    av_log_set_callback(ffmpegLogCallback);
}

std::string ffmpegVersionString() {
    return std::format("FFmpeg {} (avcodec {}.{}, avformat {}.{})", av_version_info(),
                       LIBAVCODEC_VERSION_MAJOR, LIBAVCODEC_VERSION_MINOR, LIBAVFORMAT_VERSION_MAJOR,
                       LIBAVFORMAT_VERSION_MINOR);
}

} // namespace opticmos
