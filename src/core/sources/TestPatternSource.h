#pragma once

#include "core/sources/Source.h"

#include <atomic>
#include <thread>

namespace opticmos {

// Broadcast-style test signal: colour bars, a moving sweep, a burnt-in frame
// counter/timecode and a 1 kHz tone at -18 dBFS. Once per second a white flash
// coincides with a short tone burst, which makes A/V sync visible in recordings.
class TestPatternSource final : public Source {
public:
    explicit TestPatternSource(const SourceConfig& config);
    ~TestPatternSource() override;

    bool start(SourceSink* sink) override;
    void stop() override;
    std::string description() const override;

private:
    void run();
    void renderVideo(AVFrame* frame, int64_t frameIndex);
    void renderAudio(AVFrame* frame, int64_t firstSample, int64_t frameIndex);

    SourceConfig config_;
    VideoFormat format_;
    int audioChannels_ = 2;
    SourceSink* sink_ = nullptr;
    std::atomic<bool> stop_{false};
    std::thread thread_;
    PictureBufferPool pool_;
};

} // namespace opticmos
