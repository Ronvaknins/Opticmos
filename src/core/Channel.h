#pragma once

#include "core/Config.h"
#include "core/Preview.h"
#include "core/Recorder.h"
#include "core/sources/Source.h"

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace opticmos {

struct ChannelStatus {
    SourceState inputState = SourceState::Stopped;
    std::string inputMessage;
    VideoFormat videoFormat;
    int audioChannels = 0;
    double inputFps = 0.0;
    int64_t msSinceLastFrame = -1;  // -1: no frame yet
    std::string timecode;

    bool recording = false;
    bool finalizing = false;
    bool hasRecording = false;      // `recorder` holds data (current or last recording)
    RecorderStats recorder;
};

// One ingest channel: an input, its live preview and audio meters, and the
// recorder (created per recording). All public methods are thread-safe.
class Channel final : public SourceSink {
public:
    explicit Channel(ChannelConfig config);
    ~Channel() override;

    ChannelConfig config() const;
    std::string id() const;
    std::string name() const;
    // Applies a new configuration. Restarts the input if its settings changed.
    // Refused (returns false) while recording.
    bool setConfig(const ChannelConfig& config);

    void startInput();
    void stopInput();
    bool inputRunning() const;

    bool startRecording(std::string* error = nullptr);
    void stopRecording();
    bool isRecording() const;
    bool isFinalizing() const;

    ChannelStatus status();
    PreviewImagePtr preview() const { return preview_.latest(); }
    // Peak level per audio channel (dBFS) since the previous call; returns the
    // number of channels. Cheap enough to call at display refresh rate.
    int takePeakLevels(std::array<float, 16>& peakDb);

    // SourceSink (called on capture threads)
    void onVideoFrame(VideoFramePtr frame) override;
    void onAudioFrame(AudioFramePtr frame) override;
    void onSourceState(SourceState state, const std::string& message) override;

private:
    void updateMeters(const AudioFrame& frame);
    void reapRecorders();

    // controlMutex_ serializes start/stop/configure calls and is never taken on
    // capture threads; mutex_ guards the recorder pointers and is only held
    // briefly (capture threads take it for every frame).
    mutable std::mutex controlMutex_;
    mutable std::mutex mutex_;
    ChannelConfig config_;
    std::unique_ptr<Source> source_;
    std::shared_ptr<Recorder> recorder_;
    std::vector<std::shared_ptr<Recorder>> finishing_;
    std::shared_ptr<Recorder> lastRecorder_;

    PreviewGenerator preview_;

    // Written by capture threads.
    mutable std::mutex infoMutex_;
    SourceState inputState_ = SourceState::Stopped;
    std::string inputMessage_;
    VideoFormat videoFormat_;
    std::string timecode_;
    int audioChannels_ = 0;
    std::atomic<int64_t> lastFrameNs_{0};
    std::atomic<int64_t> frameCount_{0};
    int64_t fpsFrames_ = 0;
    std::chrono::steady_clock::time_point fpsSince_ = std::chrono::steady_clock::now();
    double inputFps_ = 0.0;
    std::array<std::atomic<float>, 16> peaks_{};
};

} // namespace opticmos
