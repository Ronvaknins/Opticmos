#pragma once

// What Opticmos can record: video encoders, audio encoders and containers, the
// valid combinations between them, and which hardware encoders actually work
// on this machine (probed once at startup).

#include "core/Config.h"
#include "core/Media.h"

#include <string>
#include <vector>

namespace opticmos {

enum class EncoderVendor { Software, Nvidia, Intel, Amd };

struct Choice {
    std::string value;
    std::string label;
};

struct VideoCodecInfo {
    std::string encoder;        // FFmpeg encoder name
    std::string family;         // "H.264", "HEVC", "AV1", "ProRes", "DNxHR", "XDCAM HD422"
    std::string label;          // UI label
    EncoderVendor vendor = EncoderVendor::Software;
    AVCodecID codecId = AV_CODEC_ID_NONE;
    bool usesBitrate = true;    // false for profile-driven intra codecs (ProRes, DNxHR, XDCAM)
    bool supportsTenBit = false;
    bool supportsQuality = true;
    std::vector<Choice> profiles;   // Codec profiles; empty when not applicable
    std::string defaultProfile;
    std::vector<Choice> presets;    // Speed/quality presets; empty when not applicable
    std::string defaultPreset;

    bool hardware() const { return vendor != EncoderVendor::Software; }
};

struct AudioCodecInfo {
    std::string encoder;
    std::string label;
    AVCodecID codecId = AV_CODEC_ID_NONE;
    bool compressed = false;
    int maxChannelsPerTrack = 16;
};

struct ContainerInfo {
    std::string key;            // "mov", "mp4", "mxf", "mkv", "ts"
    std::string label;
    std::string muxer;          // FFmpeg muxer name
    std::string extension;      // ".mov"
    bool supportsFragmented = false;
    std::vector<AVCodecID> videoCodecs;
    std::vector<AVCodecID> audioCodecs;
    AudioTrackLayout preferredAudioLayout = AudioTrackLayout::Multichannel;
};

enum class Availability { Unknown, Available, NotCompiled, NoDevice };

class FormatCatalog {
public:
    static const std::vector<VideoCodecInfo>& videoCodecs();
    static const std::vector<AudioCodecInfo>& audioCodecs();
    static const std::vector<ContainerInfo>& containers();

    static const VideoCodecInfo* findVideo(const std::string& encoder);
    static const AudioCodecInfo* findAudio(const std::string& encoder);
    static const ContainerInfo* findContainer(const std::string& key);

    static bool compatible(const ContainerInfo& c, const VideoCodecInfo& v);
    static bool compatible(const ContainerInfo& c, const AudioCodecInfo& a);

    // Opens each hardware encoder once with a small test configuration.
    // Safe to call from any thread; subsequent calls return immediately.
    static void probeHardware();
    static bool probed();
    static Availability availability(const std::string& encoder);
    static std::string availabilityText(Availability a);

    // Pixel format the encoder is fed for the given settings.
    static AVPixelFormat encoderPixelFormat(const VideoCodecInfo& info, const VideoEncoderConfig& cfg);

    // Returns an empty string when the configuration can be recorded, otherwise
    // a human-readable reason.
    static std::string validate(const ChannelConfig& cfg);
};

const char* toString(EncoderVendor v);

} // namespace opticmos
