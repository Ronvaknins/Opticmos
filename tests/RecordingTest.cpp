// End-to-end: test pattern -> Channel -> Recorder -> file, then verifies the
// file with libavformat (streams, codecs, frame count, duration, timecode).

#include "TestSupport.h"

#include "core/Channel.h"
#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"

#include <chrono>
#include <cmath>
#include <map>
#include <thread>

using namespace opticmos;

namespace {

constexpr int kSkip = 77;

std::string arg(const std::map<std::string, std::string>& a, const char* key, const char* def) {
    auto it = a.find(key);
    return it == a.end() ? def : it->second;
}

} // namespace

int runRecordingTest(const std::map<std::string, std::string>& args) {
    ChannelConfig cfg;
    cfg.id = "test";
    cfg.name = "Test";
    cfg.source.type = SourceType::TestPattern;
    cfg.source.frameRate = arg(args, "fps", "25") == "29.97" ? Rational{30000, 1001} : Rational{std::stoi(arg(args, "fps", "25")), 1};
    cfg.source.interlaced = arg(args, "interlaced", "0") == "1";
    cfg.source.audioChannels = std::stoi(arg(args, "channels", "2"));
    cfg.video.encoder = arg(args, "vcodec", "libx264");
    cfg.video.profile = arg(args, "profile", "");
    cfg.video.tenBit = arg(args, "tenbit", "0") == "1";
    cfg.video.bitrateKbps = 20000;
    cfg.audio.encoder = arg(args, "acodec", "aac");
    cfg.audio.channels = cfg.source.audioChannels;
    const std::string layout = arg(args, "layout", "multi");
    cfg.audio.layout = layout == "mono" ? AudioTrackLayout::Mono : layout == "pairs" ? AudioTrackLayout::StereoPairs
                                                                                    : AudioTrackLayout::Multichannel;
    cfg.output.container = arg(args, "container", "mp4");
    cfg.output.timecode = TimecodeSource::Embedded;
    const double seconds = std::stod(arg(args, "seconds", "3"));

    const auto dir = std::filesystem::temp_directory_path() / "opticmos-tests" /
                     (cfg.video.encoder + "_" + cfg.output.container + "_" + cfg.audio.encoder);
    std::filesystem::remove_all(dir);
    cfg.output.directory = pathUtf8(dir);
    cfg.output.filenameTemplate = "{channel}";

    FormatCatalog::probeHardware();
    const Availability av = FormatCatalog::availability(cfg.video.encoder);
    if (av == Availability::NoDevice || av == Availability::NotCompiled) {
        std::fprintf(stderr, "SKIP: %s %s\n", cfg.video.encoder.c_str(), FormatCatalog::availabilityText(av).c_str());
        return kSkip;
    }
    if (std::string err = FormatCatalog::validate(cfg); !err.empty()) {
        std::fprintf(stderr, "Invalid test configuration: %s\n", err.c_str());
        return 1;
    }

    // --- Record ---
    RecorderStats stats;
    {
        Channel ch(cfg);
        ch.startInput();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (ch.status().msSinceLastFrame < 0 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::string error;
        if (!ch.startRecording(&error)) {
            std::fprintf(stderr, "startRecording failed: %s\n", error.c_str());
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int>(seconds * 1000)));
        ch.stopRecording();
        while (ch.isFinalizing()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        stats = ch.status().recorder;
        ch.stopInput();
    }
    std::fprintf(stderr, "recorded: state=%s frames=%lld dropped=%lld dup=%lld skipped=%lld bytes=%lld dur=%.3f tc=%s\n  %s\n",
                 toString(stats.state), static_cast<long long>(stats.framesWritten),
                 static_cast<long long>(stats.framesDropped), static_cast<long long>(stats.framesDuplicated),
                 static_cast<long long>(stats.framesSkipped), static_cast<long long>(stats.bytesWritten), stats.durationSec,
                 stats.startTimecode.c_str(), stats.videoDescription.c_str());
    CHECK_EQ(stats.state, RecorderState::Finished);
    CHECK(stats.error.empty());
    CHECK_EQ(stats.framesDropped, int64_t(0));
    CHECK(std::fabs(stats.durationSec - seconds) < 0.5);
    if (test::failures()) {
        std::fprintf(stderr, "error: %s\n", stats.error.c_str());
        return 1;
    }

    // --- Verify the file ---
    AVFormatContext* fmt = nullptr;
    int ret = avformat_open_input(&fmt, stats.currentFile.c_str(), nullptr, nullptr);
    if (ret < 0) {
        std::fprintf(stderr, "cannot open output %s: %s\n", stats.currentFile.c_str(), averror(ret).c_str());
        return 1;
    }
    avformat_find_stream_info(fmt, nullptr);

    const VideoCodecInfo* vi = FormatCatalog::findVideo(cfg.video.encoder);
    int videoStreams = 0, audioStreams = 0, audioChannelsTotal = 0, vIndex = -1;
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
        const AVCodecParameters* p = fmt->streams[i]->codecpar;
        if (p->codec_type == AVMEDIA_TYPE_VIDEO) {
            ++videoStreams;
            vIndex = static_cast<int>(i);
            CHECK_EQ(p->codec_id, vi->codecId);
            CHECK_EQ(p->width, 1920);
            CHECK_EQ(p->height, 1080);
        } else if (p->codec_type == AVMEDIA_TYPE_AUDIO) {
            ++audioStreams;
            audioChannelsTotal += p->ch_layout.nb_channels;
        }
    }
    CHECK_EQ(videoStreams, 1);
    CHECK_EQ(audioChannelsTotal, cfg.audio.channels);
    const int expectTracks = cfg.audio.layout == AudioTrackLayout::Mono ? cfg.audio.channels
                             : cfg.audio.layout == AudioTrackLayout::StereoPairs || (cfg.audio.encoder == "aac" && cfg.audio.channels > 2)
                                 ? (cfg.audio.channels + 1) / 2
                                 : 1;
    CHECK_EQ(audioStreams, expectTracks);

    int64_t packets = 0;
    AVPacket* pkt = av_packet_alloc();
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == vIndex) ++packets;
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
    CHECK_EQ(packets, stats.framesWritten);

    const AVDictionaryEntry* tc = av_dict_get(fmt->streams[vIndex]->metadata, "timecode", nullptr, 0);
    if (!tc) tc = av_dict_get(fmt->metadata, "timecode", nullptr, 0);
    if (cfg.output.container == "mov" || cfg.output.container == "mxf") {
        CHECK(tc != nullptr);
        if (tc) std::fprintf(stderr, "  file timecode: %s\n", tc->value);
    }
    std::fprintf(stderr, "  file: %s, %d video + %d audio stream(s), %lld video packets, %.3f s\n",
                 stats.currentFile.c_str(), videoStreams, audioStreams, static_cast<long long>(packets),
                 fmt->duration > 0 ? static_cast<double>(fmt->duration) / AV_TIME_BASE : 0.0);
    avformat_close_input(&fmt);

    if (test::failures() == 0) std::filesystem::remove_all(dir);
    return test::failures() ? 1 : 0;
}
