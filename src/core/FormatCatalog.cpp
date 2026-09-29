#include "core/FormatCatalog.h"

#include "core/Log.h"

#include <algorithm>
#include <map>
#include <mutex>

namespace opticmos {

namespace {

std::vector<Choice> nvencPresets() {
    return {{"p1", "P1 - fastest"}, {"p2", "P2"}, {"p3", "P3"}, {"p4", "P4 - balanced"},
            {"p5", "P5"},           {"p6", "P6"}, {"p7", "P7 - best quality"}};
}
std::vector<Choice> qsvPresets() {
    return {{"veryfast", "Very fast"}, {"faster", "Faster"}, {"fast", "Fast"},
            {"medium", "Medium"},      {"slow", "Slow"},     {"veryslow", "Very slow"}};
}
std::vector<Choice> amfPresets() {
    return {{"speed", "Speed"}, {"balanced", "Balanced"}, {"quality", "Quality"}};
}
std::vector<Choice> x26xPresets() {
    return {{"ultrafast", "Ultrafast"}, {"superfast", "Superfast"}, {"veryfast", "Very fast"},
            {"faster", "Faster"},       {"fast", "Fast"},           {"medium", "Medium"}};
}

std::vector<VideoCodecInfo> buildVideoCodecs() {
    std::vector<VideoCodecInfo> v;
    auto add = [&](VideoCodecInfo info) { v.push_back(std::move(info)); };

    // GPU encoders first: they are the default choice for multi-channel ingest.
    add({"h264_nvenc", "H.264", "H.264 - NVIDIA NVENC", EncoderVendor::Nvidia, AV_CODEC_ID_H264, true, false, true, {}, "", nvencPresets(), "p4"});
    add({"hevc_nvenc", "HEVC", "HEVC - NVIDIA NVENC", EncoderVendor::Nvidia, AV_CODEC_ID_HEVC, true, true, true, {}, "", nvencPresets(), "p4"});
    add({"av1_nvenc", "AV1", "AV1 - NVIDIA NVENC", EncoderVendor::Nvidia, AV_CODEC_ID_AV1, true, true, true, {}, "", nvencPresets(), "p4"});
    add({"h264_qsv", "H.264", "H.264 - Intel Quick Sync", EncoderVendor::Intel, AV_CODEC_ID_H264, true, false, true, {}, "", qsvPresets(), "faster"});
    add({"hevc_qsv", "HEVC", "HEVC - Intel Quick Sync", EncoderVendor::Intel, AV_CODEC_ID_HEVC, true, true, true, {}, "", qsvPresets(), "faster"});
    add({"av1_qsv", "AV1", "AV1 - Intel Quick Sync", EncoderVendor::Intel, AV_CODEC_ID_AV1, true, true, true, {}, "", qsvPresets(), "faster"});
    add({"h264_amf", "H.264", "H.264 - AMD AMF", EncoderVendor::Amd, AV_CODEC_ID_H264, true, false, true, {}, "", amfPresets(), "balanced"});
    add({"hevc_amf", "HEVC", "HEVC - AMD AMF", EncoderVendor::Amd, AV_CODEC_ID_HEVC, true, true, true, {}, "", amfPresets(), "balanced"});
    add({"av1_amf", "AV1", "AV1 - AMD AMF", EncoderVendor::Amd, AV_CODEC_ID_AV1, true, true, true, {}, "", amfPresets(), "balanced"});

    // Software encoders.
    add({"libx264", "H.264", "H.264 - x264 (CPU)", EncoderVendor::Software, AV_CODEC_ID_H264, true, true, true, {}, "", x26xPresets(), "veryfast"});
    add({"libx265", "HEVC", "HEVC - x265 (CPU)", EncoderVendor::Software, AV_CODEC_ID_HEVC, true, true, true, {}, "", x26xPresets(), "superfast"});
    add({"prores_ks", "ProRes", "Apple ProRes (CPU)", EncoderVendor::Software, AV_CODEC_ID_PRORES, false, true, false,
         {{"0", "ProRes 422 Proxy"}, {"1", "ProRes 422 LT"}, {"2", "ProRes 422"}, {"3", "ProRes 422 HQ"},
          {"4", "ProRes 4444"}, {"5", "ProRes 4444 XQ"}},
         "2", {}, ""});
    add({"dnxhd", "DNxHR", "Avid DNxHR (CPU)", EncoderVendor::Software, AV_CODEC_ID_DNXHD, false, true, false,
         {{"dnxhr_lb", "DNxHR LB"}, {"dnxhr_sq", "DNxHR SQ"}, {"dnxhr_hq", "DNxHR HQ"},
          {"dnxhr_hqx", "DNxHR HQX (10-bit)"}, {"dnxhr_444", "DNxHR 444 (10-bit)"}},
         "dnxhr_sq", {}, ""});
    add({"mpeg2video", "XDCAM HD422", "XDCAM HD422 50 Mb/s (CPU)", EncoderVendor::Software, AV_CODEC_ID_MPEG2VIDEO,
         false, false, false, {}, "", {}, ""});
    return v;
}

std::vector<AudioCodecInfo> buildAudioCodecs() {
    return {
        {"pcm_s24le", "PCM 24-bit", AV_CODEC_ID_PCM_S24LE, false, 16},
        {"pcm_s16le", "PCM 16-bit", AV_CODEC_ID_PCM_S16LE, false, 16},
        {"aac", "AAC", AV_CODEC_ID_AAC, true, 2},
    };
}

std::vector<ContainerInfo> buildContainers() {
    return {
        {"mov", "QuickTime (.mov)", "mov", ".mov", true,
         {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_AV1, AV_CODEC_ID_PRORES, AV_CODEC_ID_DNXHD, AV_CODEC_ID_MPEG2VIDEO},
         {AV_CODEC_ID_PCM_S24LE, AV_CODEC_ID_PCM_S16LE, AV_CODEC_ID_AAC},
         AudioTrackLayout::Multichannel},
        {"mxf", "MXF OP1a (.mxf)", "mxf", ".mxf", false,
         {AV_CODEC_ID_MPEG2VIDEO, AV_CODEC_ID_DNXHD, AV_CODEC_ID_H264, AV_CODEC_ID_PRORES},
         {AV_CODEC_ID_PCM_S24LE, AV_CODEC_ID_PCM_S16LE},
         AudioTrackLayout::Mono},
        {"mp4", "MPEG-4 (.mp4)", "mp4", ".mp4", true,
         {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_AV1},
         {AV_CODEC_ID_AAC},
         AudioTrackLayout::StereoPairs},
        {"mkv", "Matroska (.mkv)", "matroska", ".mkv", false,
         {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_AV1, AV_CODEC_ID_PRORES, AV_CODEC_ID_MPEG2VIDEO},
         {AV_CODEC_ID_PCM_S24LE, AV_CODEC_ID_PCM_S16LE, AV_CODEC_ID_AAC},
         AudioTrackLayout::Multichannel},
        {"ts", "MPEG transport stream (.ts)", "mpegts", ".ts", false,
         {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_MPEG2VIDEO},
         {AV_CODEC_ID_AAC},
         AudioTrackLayout::StereoPairs},
    };
}

struct ProbeState {
    std::mutex mutex;
    bool done = false;
    std::map<std::string, Availability> results;
};

ProbeState& probeState() {
    static ProbeState s;
    return s;
}

Availability probeEncoder(const VideoCodecInfo& info) {
    const AVCodec* codec = avcodec_find_encoder_by_name(info.encoder.c_str());
    if (!codec) return Availability::NotCompiled;
    if (!info.hardware()) return Availability::Available;

    CodecContextPtr ctx(avcodec_alloc_context3(codec));
    if (!ctx) return Availability::NoDevice;
    VideoEncoderConfig cfg;
    ctx->width = 1280;
    ctx->height = 720;
    ctx->pix_fmt = FormatCatalog::encoderPixelFormat(info, cfg);
    ctx->time_base = AVRational{1, 25};
    ctx->framerate = AVRational{25, 1};
    ctx->bit_rate = 4'000'000;

    // Silence the expected "no device" errors while probing.
    const int oldLevel = av_log_get_level();
    av_log_set_level(AV_LOG_FATAL);
    const int ret = avcodec_open2(ctx.get(), codec, nullptr);
    av_log_set_level(oldLevel);
    if (ret < 0) {
        logDebug("catalog", "{} not usable: {}", info.encoder, averror(ret));
        return Availability::NoDevice;
    }
    return Availability::Available;
}

bool contains(const std::vector<AVCodecID>& ids, AVCodecID id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

const std::vector<VideoCodecInfo>& FormatCatalog::videoCodecs() {
    static const auto v = buildVideoCodecs();
    return v;
}
const std::vector<AudioCodecInfo>& FormatCatalog::audioCodecs() {
    static const auto v = buildAudioCodecs();
    return v;
}
const std::vector<ContainerInfo>& FormatCatalog::containers() {
    static const auto v = buildContainers();
    return v;
}

const VideoCodecInfo* FormatCatalog::findVideo(const std::string& encoder) {
    for (auto& v : videoCodecs())
        if (v.encoder == encoder) return &v;
    return nullptr;
}
const AudioCodecInfo* FormatCatalog::findAudio(const std::string& encoder) {
    for (auto& a : audioCodecs())
        if (a.encoder == encoder) return &a;
    return nullptr;
}
const ContainerInfo* FormatCatalog::findContainer(const std::string& key) {
    for (auto& c : containers())
        if (c.key == key) return &c;
    return nullptr;
}

bool FormatCatalog::compatible(const ContainerInfo& c, const VideoCodecInfo& v) {
    if (!contains(c.videoCodecs, v.codecId)) return false;
    // Double-check with the muxer's own tag tables where it has them (0 = definitely not).
    const AVOutputFormat* fmt = av_guess_format(c.muxer.c_str(), nullptr, nullptr);
    return fmt && avformat_query_codec(fmt, v.codecId, FF_COMPLIANCE_NORMAL) != 0;
}

bool FormatCatalog::compatible(const ContainerInfo& c, const AudioCodecInfo& a) {
    if (!contains(c.audioCodecs, a.codecId)) return false;
    const AVOutputFormat* fmt = av_guess_format(c.muxer.c_str(), nullptr, nullptr);
    return fmt && avformat_query_codec(fmt, a.codecId, FF_COMPLIANCE_NORMAL) != 0;
}

void FormatCatalog::probeHardware() {
    auto& s = probeState();
    std::lock_guard lock(s.mutex);
    if (s.done) return;
    for (const auto& info : videoCodecs()) s.results[info.encoder] = probeEncoder(info);
    for (const auto& info : audioCodecs())
        s.results[info.encoder] =
            avcodec_find_encoder_by_name(info.encoder.c_str()) ? Availability::Available : Availability::NotCompiled;
    s.done = true;

    std::string summary;
    for (const auto& info : videoCodecs()) {
        if (!info.hardware()) continue;
        if (s.results[info.encoder] == Availability::Available) summary += (summary.empty() ? "" : ", ") + info.encoder;
    }
    logInfo("catalog", "Hardware encoders available: {}", summary.empty() ? "none" : summary);
}

bool FormatCatalog::probed() {
    auto& s = probeState();
    std::unique_lock lock(s.mutex, std::try_to_lock);
    return lock.owns_lock() && s.done;
}

Availability FormatCatalog::availability(const std::string& encoder) {
    auto& s = probeState();
    std::unique_lock lock(s.mutex, std::try_to_lock);
    if (lock.owns_lock() && s.done) {
        auto it = s.results.find(encoder);
        return it == s.results.end() ? Availability::NotCompiled : it->second;
    }
    return Availability::Unknown;
}

std::string FormatCatalog::availabilityText(Availability a) {
    switch (a) {
    case Availability::Unknown: return "checking...";
    case Availability::Available: return "available";
    case Availability::NotCompiled: return "not included in this FFmpeg build";
    case Availability::NoDevice: return "no compatible GPU/driver found";
    }
    return "";
}

AVPixelFormat FormatCatalog::encoderPixelFormat(const VideoCodecInfo& info, const VideoEncoderConfig& cfg) {
    const bool ten = cfg.tenBit && info.supportsTenBit;
    AVPixelFormat want = AV_PIX_FMT_YUV420P;
    switch (info.vendor) {
    case EncoderVendor::Nvidia: want = ten ? AV_PIX_FMT_P010LE : AV_PIX_FMT_YUV420P; break;
    case EncoderVendor::Intel:
    case EncoderVendor::Amd: want = ten ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12; break;
    case EncoderVendor::Software:
        switch (info.codecId) {
        case AV_CODEC_ID_PRORES: {
            const std::string& p = cfg.profile.empty() ? info.defaultProfile : cfg.profile;
            want = (p == "4" || p == "5") ? AV_PIX_FMT_YUV444P10LE : AV_PIX_FMT_YUV422P10LE;
            break;
        }
        case AV_CODEC_ID_DNXHD: {
            const std::string& p = cfg.profile.empty() ? info.defaultProfile : cfg.profile;
            want = p == "dnxhr_444" ? AV_PIX_FMT_YUV444P10LE
                   : p == "dnxhr_hqx" ? AV_PIX_FMT_YUV422P10LE
                                      : AV_PIX_FMT_YUV422P;
            break;
        }
        case AV_CODEC_ID_MPEG2VIDEO: want = AV_PIX_FMT_YUV422P; break;
        default: want = ten ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P; break;
        }
        break;
    }

    // Respect what this particular FFmpeg build's encoder accepts.
    const AVCodec* codec = avcodec_find_encoder_by_name(info.encoder.c_str());
    if (!codec) return want;
    const void* cfgs = nullptr;
    int count = 0;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, &cfgs, &count) < 0 || !cfgs)
        return want;
    auto fmts = static_cast<const AVPixelFormat*>(cfgs);
    for (int i = 0; i < count; ++i)
        if (fmts[i] == want) return want;
    return count > 0 ? fmts[0] : want;
}

std::string FormatCatalog::validate(const ChannelConfig& cfg) {
    const VideoCodecInfo* v = findVideo(cfg.video.encoder);
    if (!v) return "Unknown video encoder '" + cfg.video.encoder + "'.";
    const Availability av = availability(v->encoder);
    if (av == Availability::NotCompiled || av == Availability::NoDevice)
        return v->label + " is not usable: " + availabilityText(av) + ".";

    const ContainerInfo* c = findContainer(cfg.output.container);
    if (!c) return "Unknown container '" + cfg.output.container + "'.";
    if (!compatible(*c, *v)) return v->family + " cannot be stored in " + c->label + ".";

    if (cfg.audio.enabled) {
        const AudioCodecInfo* a = findAudio(cfg.audio.encoder);
        if (!a) return "Unknown audio encoder '" + cfg.audio.encoder + "'.";
        if (!compatible(*c, *a)) return a->label + " audio cannot be stored in " + c->label + ".";
        if (cfg.audio.channels < 1 || cfg.audio.channels > 16) return "Audio channel count must be 1-16.";
    }

    if (cfg.output.directory.empty()) return "Choose an output folder.";
    if (cfg.source.type == SourceType::Stream && cfg.source.url.empty()) return "Enter a stream URL.";
    return {};
}

const char* toString(EncoderVendor v) {
    switch (v) {
    case EncoderVendor::Software: return "CPU";
    case EncoderVendor::Nvidia: return "NVIDIA";
    case EncoderVendor::Intel: return "Intel";
    case EncoderVendor::Amd: return "AMD";
    }
    return "";
}

const char* toString(SourceType t) {
    switch (t) {
    case SourceType::TestPattern: return "testpattern";
    case SourceType::DeckLink: return "decklink";
    case SourceType::Stream: return "stream";
    }
    return "";
}
const char* toString(RateControl rc) {
    switch (rc) {
    case RateControl::VBR: return "vbr";
    case RateControl::CBR: return "cbr";
    case RateControl::ConstantQuality: return "cq";
    }
    return "";
}
const char* toString(AudioTrackLayout l) {
    switch (l) {
    case AudioTrackLayout::Multichannel: return "multichannel";
    case AudioTrackLayout::StereoPairs: return "stereo-pairs";
    case AudioTrackLayout::Mono: return "mono";
    }
    return "";
}
const char* toString(TimecodeSource t) {
    switch (t) {
    case TimecodeSource::Embedded: return "embedded";
    case TimecodeSource::TimeOfDay: return "time-of-day";
    case TimecodeSource::Zero: return "zero";
    }
    return "";
}

} // namespace opticmos
