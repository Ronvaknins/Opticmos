// opticmos-cli: headless front end to the Opticmos engine. Useful for servers,
// scripting, automated tests and diagnosing capture hardware.

#include "core/Channel.h"
#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"
#include "core/Platform.h"
#include "core/sources/DeckLinkDevices.h"
#include "core/sources/Source.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace opticmos;

namespace {

std::atomic<bool> g_interrupted{false};

void onSignal(int) { g_interrupted = true; }

void printUsage() {
    std::puts(
        "Opticmos " OPTICMOS_VERSION " - multi-channel ingest recorder (command line)\n"
        "\n"
        "Usage:\n"
        "  opticmos-cli devices                 List DeckLink inputs and usable encoders\n"
        "  opticmos-cli record [options]        Record one channel until Ctrl+C or --duration\n"
        "  opticmos-cli analyze [input options] Measure how smoothly an input delivers frames (--duration, default 20 s)\n"
        "\n"
        "Input:\n"
        "  --source test|decklink|stream       (default: test)\n"
        "  --url URL                           stream input: srt://, rtsp://, rtmp://, udp://, file\n"
        "  --device N                          DeckLink device index (default 0)\n"
        "  --mode FOURCC|auto                  DeckLink display mode, e.g. Hi50, Hp25 (default auto)\n"
        "  --capture-10bit                     DeckLink: capture v210 instead of 8-bit\n"
        "  --no-hw-decode                      stream: decode on the CPU instead of D3D11VA\n"
        "  --size WxH  --fps N[/D]             test pattern geometry (default 1920x1080, 25)\n"
        "  --interlaced                        test pattern: top field first (--fps 25 gives 50i)\n"
        "  --audio-channels N                  channels to capture and record (default 2)\n"
        "\n"
        "Encoding:\n"
        "  --vcodec NAME                       h264_nvenc, hevc_nvenc, av1_nvenc, *_qsv, *_amf, libx264,\n"
        "                                      libx265, prores_ks, dnxhd, mpeg2video (XDCAM HD422)\n"
        "  --profile P                         ProRes 0-5, DNxHR dnxhr_lb|sq|hq|hqx|444\n"
        "  --bitrate MBPS  --rc vbr|cbr|cq  --quality Q  --preset P  --gop SECONDS  --10bit\n"
        "  --acodec pcm_s24le|pcm_s16le|aac    --layout multi|pairs|mono   --no-audio\n"
        "\n"
        "Output:\n"
        "  --container mov|mxf|mp4|mkv|ts      (default mov)\n"
        "  --out DIR  --name TEMPLATE          template tokens: {channel} {date} {time} {seg} ...\n"
        "  --segment MINUTES  --no-fragment  --timecode embedded|tod|zero\n"
        "  --duration SECONDS                  stop automatically\n"
        "  --channel-name NAME  --verbose\n");
}

int listDevices() {
    std::printf("%s\n\n", ffmpegVersionString().c_str());
    std::printf("DeckLink: ");
    const std::string status = deckLinkDriverStatus();
    if (!status.empty()) {
        std::printf("%s\n", status.c_str());
    } else {
        auto devices = enumerateDeckLinkDevices();
        std::printf("%zu capture device(s)\n", devices.size());
        for (const auto& d : devices) {
            std::printf("  [%d] %s (%s) id=%llx, %d audio ch%s\n", d.index, d.displayName.c_str(), d.modelName.c_str(),
                        static_cast<unsigned long long>(d.persistentId), d.maxAudioChannels,
                        d.supportsFormatDetection ? ", auto-detect" : "");
            for (const auto& m : d.modes) {
                VideoFormat vf;
                vf.width = m.width;
                vf.height = m.height;
                vf.frameRate = m.frameRate;
                vf.fieldOrder = m.fieldOrder;
                vf.pixelFormat = AV_PIX_FMT_UYVY422;
                std::printf("      %s  %-16s %s\n", m.fourcc.c_str(), m.name.c_str(), vf.shortName().c_str());
            }
        }
    }

    std::printf("\nVideo encoders:\n");
    FormatCatalog::probeHardware();
    for (const auto& v : FormatCatalog::videoCodecs())
        std::printf("  %-12s %-30s %s\n", v.encoder.c_str(), v.label.c_str(),
                    FormatCatalog::availabilityText(FormatCatalog::availability(v.encoder)).c_str());
    return 0;
}

bool parseRate(const std::string& s, Rational& out) {
    static const std::map<std::string, Rational> named = {
        {"23.976", {24000, 1001}}, {"23.98", {24000, 1001}}, {"29.97", {30000, 1001}}, {"59.94", {60000, 1001}}};
    if (auto it = named.find(s); it != named.end()) {
        out = it->second;
        return true;
    }
    int num = 0, den = 1;
    if (std::sscanf(s.c_str(), "%d/%d", &num, &den) >= 1 && num > 0 && den > 0) {
        out = Rational{num, den};
        return true;
    }
    return false;
}

// Parses the options shared by `record` and `analyze`. Returns 0 on success,
// otherwise the process exit code.
int parseOptions(int argc, char** argv, ChannelConfig& cfg, double& duration) {
    cfg.id = "cli";
    cfg.name = "CLI";
    cfg.video.encoder = "h264_nvenc";
    cfg.output.directory = pathUtf8(std::filesystem::current_path());

    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Missing value for %s\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--source") {
            const std::string s = next();
            cfg.source.type = s == "decklink" ? SourceType::DeckLink : s == "stream" ? SourceType::Stream : SourceType::TestPattern;
        } else if (a == "--url") {
            cfg.source.url = next();
            cfg.source.type = SourceType::Stream;
        } else if (a == "--device") cfg.source.deckLinkIndex = std::stoi(next());
        else if (a == "--mode") cfg.source.deckLinkMode = next();
        else if (a == "--capture-10bit") cfg.source.tenBit = true;
        else if (a == "--no-hw-decode") cfg.source.hardwareDecode = false;
        else if (a == "--interlaced") cfg.source.interlaced = true;
        else if (a == "--size") std::sscanf(next().c_str(), "%dx%d", &cfg.source.width, &cfg.source.height);
        else if (a == "--fps") {
            if (!parseRate(next(), cfg.source.frameRate)) return std::fprintf(stderr, "Invalid --fps\n"), 2;
        } else if (a == "--audio-channels") cfg.source.audioChannels = cfg.audio.channels = std::stoi(next());
        else if (a == "--vcodec") cfg.video.encoder = next();
        else if (a == "--profile") cfg.video.profile = next();
        else if (a == "--bitrate") cfg.video.bitrateKbps = static_cast<int>(std::stod(next()) * 1000);
        else if (a == "--rc") {
            const std::string rc = next();
            cfg.video.rateControl = rc == "cbr" ? RateControl::CBR : rc == "cq" ? RateControl::ConstantQuality : RateControl::VBR;
        } else if (a == "--quality") cfg.video.quality = std::stoi(next());
        else if (a == "--preset") cfg.video.preset = next();
        else if (a == "--gop") cfg.video.gopSeconds = std::stod(next());
        else if (a == "--10bit") cfg.video.tenBit = true;
        else if (a == "--acodec") cfg.audio.encoder = next();
        else if (a == "--layout") {
            const std::string l = next();
            cfg.audio.layout = l == "mono" ? AudioTrackLayout::Mono : l == "pairs" ? AudioTrackLayout::StereoPairs : AudioTrackLayout::Multichannel;
        } else if (a == "--no-audio") cfg.audio.enabled = false;
        else if (a == "--container") cfg.output.container = next();
        else if (a == "--out") cfg.output.directory = next();
        else if (a == "--name") cfg.output.filenameTemplate = next();
        else if (a == "--segment") cfg.output.segmentMinutes = std::stoi(next());
        else if (a == "--no-fragment") cfg.output.fragmented = false;
        else if (a == "--timecode") {
            const std::string t = next();
            cfg.output.timecode = t == "tod" ? TimecodeSource::TimeOfDay : t == "zero" ? TimecodeSource::Zero : TimecodeSource::Embedded;
        } else if (a == "--duration") duration = std::stod(next());
        else if (a == "--channel-name") cfg.name = next();
        else if (a == "--verbose") Log::setLevel(LogLevel::Debug);
        else {
            std::fprintf(stderr, "Unknown option %s\n\n", a.c_str());
            printUsage();
            return 2;
        }
    }
    return 0;
}

// Measures how evenly an input delivers frames: arrival-interval statistics
// (what the preview and recorder experience) and gaps in the source's own
// timestamps (frames missing upstream).
class ArrivalProbe final : public SourceSink {
public:
    struct Sample {
        std::chrono::steady_clock::time_point arrival;
        TimeUs pts;
    };

    void onVideoFrame(VideoFramePtr frame) override {
        std::lock_guard lock(mutex_);
        samples_.push_back({std::chrono::steady_clock::now(), frame->pts});
        format_ = frame->format;
    }
    void onAudioFrame(AudioFramePtr) override { ++audioFrames_; }
    void onSourceState(SourceState, const std::string&) override {}

    std::vector<Sample> samples() {
        std::lock_guard lock(mutex_);
        return samples_;
    }
    VideoFormat format() {
        std::lock_guard lock(mutex_);
        return format_;
    }
    int64_t audioFrames() const { return audioFrames_; }

private:
    std::mutex mutex_;
    std::vector<Sample> samples_;
    VideoFormat format_;
    std::atomic<int64_t> audioFrames_{0};
};

int analyze(int argc, char** argv) {
    ChannelConfig cfg;
    double duration = 20.0;
    if (int rc = parseOptions(argc, argv, cfg, duration)) return rc;
    if (duration <= 0) duration = 20.0;

    auto source = createSource(cfg.source);
    if (!source) {
        std::fprintf(stderr, "This input type is not available in this build\n");
        return 2;
    }
    ArrivalProbe probe;
    std::fprintf(stderr, "Analyzing %s for %.0f s...\n", source->description().c_str(), duration);
    source->start(&probe);
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(duration * 1000));
    while (!g_interrupted && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    source->stop();

    auto samples = probe.samples();
    const VideoFormat fmt = probe.format();
    if (samples.size() < 10 || !fmt.valid()) {
        std::printf("Not enough video received (%zu frames)\n", samples.size());
        return 3;
    }
    // Skip the first 2 s: connection set-up is not steady state.
    const auto warm = samples.front().arrival + std::chrono::seconds(2);
    std::vector<double> intervals;
    for (size_t i = 1; i < samples.size(); ++i)
        if (samples[i].arrival >= warm)
            intervals.push_back(std::chrono::duration<double, std::milli>(samples[i].arrival - samples[i - 1].arrival).count());
    if (intervals.empty()) {
        std::printf("Not enough video received after warm-up\n");
        return 3;
    }
    const double frameMs = static_cast<double>(fmt.frameDurationUs()) / 1000.0;
    int64_t late = 0, bursts = 0, missing = 0;
    for (double v : intervals) {
        if (v > 2.0 * frameMs) ++late;
        if (v < 0.25 * frameMs) ++bursts;
    }
    for (size_t i = 1; i < samples.size(); ++i) {
        const double d = static_cast<double>(samples[i].pts - samples[i - 1].pts) / 1000.0;
        if (d > 1.5 * frameMs) missing += static_cast<int64_t>(std::lround(d / frameMs)) - 1;
    }
    std::vector<double> sorted = intervals;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&](double q) { return sorted[static_cast<size_t>(q * static_cast<double>(sorted.size() - 1))]; };
    const double seconds =
        std::chrono::duration<double>(samples.back().arrival - samples.front().arrival).count();

    std::printf("Input:              %s\n", fmt.describe().c_str());
    std::printf("Video frames:       %zu in %.1f s (%.2f fps delivered, nominal %.2f)\n", samples.size(), seconds,
                static_cast<double>(samples.size() - 1) / seconds, fmt.frameRate.toDouble());
    std::printf("Audio frames:       %lld\n", static_cast<long long>(probe.audioFrames()));
    std::printf("Arrival interval:   min %.1f  median %.1f  p95 %.1f  p99 %.1f  max %.1f ms (ideal %.1f)\n",
                sorted.front(), pct(0.5), pct(0.95), pct(0.99), sorted.back(), frameMs);
    std::printf("Late (> 2 frames):  %lld   <- visible stalls\n", static_cast<long long>(late));
    std::printf("Bursts (< 1/4):     %lld   <- frames arriving back to back\n", static_cast<long long>(bursts));
    std::printf("Missing in source:  %lld frame(s) (timestamp gaps upstream)\n", static_cast<long long>(missing));
    return 0;
}

int record(int argc, char** argv) {
    ChannelConfig cfg;
    double duration = 0.0;
    if (int rc = parseOptions(argc, argv, cfg, duration)) return rc;

    FormatCatalog::probeHardware();
    if (std::string err = FormatCatalog::validate(cfg); !err.empty()) {
        std::fprintf(stderr, "Invalid configuration: %s\n", err.c_str());
        return 2;
    }

    Channel channel(cfg);
    channel.startInput();

    // Wait for the first frame so the recording starts on live video.
    const auto waitUntil = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!g_interrupted && channel.status().msSinceLastFrame < 0) {
        if (std::chrono::steady_clock::now() > waitUntil) {
            const auto st = channel.status();
            std::fprintf(stderr, "No video from input after 15 s (%s: %s)\n", toString(st.inputState), st.inputMessage.c_str());
            return 3;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (g_interrupted) return 130;

    std::string error;
    if (!channel.startRecording(&error)) {
        std::fprintf(stderr, "Cannot record: %s\n", error.c_str());
        return 3;
    }
    const auto started = std::chrono::steady_clock::now();
    while (!g_interrupted) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const auto st = channel.status();
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        std::fprintf(stderr, "\r[%s] %6.1fs  %lld frames  drop %lld  dup %lld  %.1f MB  %.0f kb/s   ",
                     toString(st.recorder.state), st.recorder.durationSec, static_cast<long long>(st.recorder.framesWritten),
                     static_cast<long long>(st.recorder.framesDropped), static_cast<long long>(st.recorder.framesDuplicated),
                     static_cast<double>(st.recorder.bytesWritten) / 1e6, st.recorder.averageBitrateKbps);
        if (!st.recording) break;  // failed on its own
        if (duration > 0 && elapsed >= duration) break;
    }
    std::fprintf(stderr, "\n");

    channel.stopRecording();
    while (channel.isFinalizing()) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    channel.stopInput();

    const auto st = channel.status();
    const RecorderStats& r = st.recorder;
    std::printf("state=%s frames=%lld dropped=%lld duplicated=%lld skipped=%lld bytes=%lld duration=%.3f timecode=%s\n",
                toString(r.state), static_cast<long long>(r.framesWritten), static_cast<long long>(r.framesDropped),
                static_cast<long long>(r.framesDuplicated), static_cast<long long>(r.framesSkipped),
                static_cast<long long>(r.bytesWritten), r.durationSec, r.startTimecode.c_str());
    if (!r.error.empty()) std::printf("error=%s\n", r.error.c_str());
    if (!r.currentFile.empty()) std::printf("file=%s\n", r.currentFile.c_str());
    return r.state == RecorderState::Finished ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    Log::setConsoleOutput(true);
    installFfmpegLogBridge();
    platform::installCrashHandler(std::filesystem::temp_directory_path() / "opticmos-dumps");
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") {
        printUsage();
        return argc < 2 ? 2 : 0;
    }
    const std::string cmd = argv[1];
    if (cmd == "devices") return listDevices();
    if (cmd == "record") return record(argc, argv);
    if (cmd == "analyze") return analyze(argc, argv);
    std::fprintf(stderr, "Unknown command '%s'\n\n", cmd.c_str());
    printUsage();
    return 2;
}
