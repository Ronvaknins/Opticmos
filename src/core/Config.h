#pragma once

// Plain configuration structs. They carry no behaviour and no Qt types so the
// engine, CLI and tests share them; the desktop app serializes them to JSON.

#include "core/Media.h"

#include <string>

namespace opticmos {

enum class SourceType { TestPattern, DeckLink, Stream };

struct SourceConfig {
    SourceType type = SourceType::TestPattern;

    // --- DeckLink ---
    int64_t deckLinkPersistentId = 0;  // Stable across reboots/slot order when non-zero.
    int deckLinkIndex = 0;             // Fallback when no persistent id is known.
    std::string deckLinkMode = "auto"; // FourCC of BMDDisplayMode ("Hi50", "Hp25", ...) or "auto".
    bool tenBit = false;               // Capture v210 instead of 8-bit UYVY.

    // --- Network / file stream (anything libavformat opens) ---
    std::string url;                   // srt://, rtsp://, rtmp://, udp://, http(s)://, file path
    std::string rtspTransport = "tcp";
    bool hardwareDecode = true;        // D3D11VA when available, software otherwise.
    int timeoutMs = 5000;              // No data for this long => reconnect.
    int reconnectDelayMs = 2000;

    // --- Test pattern ---
    int width = 1920;
    int height = 1080;
    Rational frameRate{25, 1};
    bool interlaced = false;           // Top field first, e.g. 1080i50 at frameRate 25.

    // --- Common ---
    int audioChannels = 2;             // Channels requested from the source (DeckLink: 2, 8 or 16).

    bool operator==(const SourceConfig&) const = default;
};

enum class RateControl { VBR, CBR, ConstantQuality };

struct VideoEncoderConfig {
    std::string encoder = "h264_nvenc"; // FFmpeg encoder name, see FormatCatalog.
    std::string profile;                // Codec-specific (ProRes "3" = HQ, DNxHR "dnxhr_hq", ...).
    RateControl rateControl = RateControl::VBR;
    int bitrateKbps = 25000;
    int maxBitrateKbps = 0;             // 0 = 1.5x bitrate for VBR.
    int quality = 23;                   // CQ / CRF / QP for ConstantQuality.
    std::string preset;                 // Encoder preset, empty = catalog default.
    double gopSeconds = 1.0;            // Keyframe interval for long-GOP codecs.
    int bFrames = -1;                   // -1 = encoder default.
    bool tenBit = false;                // 10-bit output where the codec supports it.
};

enum class AudioTrackLayout { Multichannel, StereoPairs, Mono };

struct AudioEncoderConfig {
    bool enabled = true;
    std::string encoder = "pcm_s24le";  // "pcm_s16le", "pcm_s24le", "aac"
    int channels = 2;                   // Source channels to record.
    AudioTrackLayout layout = AudioTrackLayout::Multichannel;
    int bitrateKbps = 256;              // Per track, compressed codecs only.
};

enum class TimecodeSource { Embedded, TimeOfDay, Zero };

struct OutputConfig {
    std::string container = "mov";      // Key from FormatCatalog::containers().
    std::string directory;
    std::string filenameTemplate = "{channel}_{date}_{time}";
    int segmentMinutes = 0;             // 0 = one file per recording.
    bool fragmented = true;             // MOV/MP4: fragmented = readable after a crash / while growing.
    TimecodeSource timecode = TimecodeSource::Embedded; // Embedded falls back to time of day.
};

struct ChannelConfig {
    std::string id;                     // Stable identifier (UUID).
    std::string name = "Channel";
    bool autoStartInput = true;         // Open the input (and preview) at application start.
    SourceConfig source;
    VideoEncoderConfig video;
    AudioEncoderConfig audio;
    OutputConfig output;
};

const char* toString(SourceType t);
const char* toString(RateControl rc);
const char* toString(AudioTrackLayout l);
const char* toString(TimecodeSource t);

} // namespace opticmos
