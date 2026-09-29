#pragma once

#include "core/sources/Source.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace opticmos {

// Ingests anything libavformat can open: SRT, RTSP, RTMP, UDP/RTP multicast,
// HLS/HTTP and files. Decodes with D3D11VA where possible, reconnects forever
// with a back-off, and keeps a continuous timeline across reconnects so a
// running recording sees a gap (filled by the recorder) rather than a restart.
class StreamSource final : public Source {
public:
    explicit StreamSource(const SourceConfig& config);
    ~StreamSource() override;

    bool start(SourceSink* sink) override;
    void stop() override;
    std::string description() const override;

private:
    struct Session;

    void run();
    bool openSession(Session& s);
    void readLoop(Session& s);
    void emitVideo(Session& s, AVFrame* decoded);
    void emitAudio(Session& s, AVFrame* decoded);
    TimeUs mapTimestamp(Session& s, int64_t ts, AVRational tb);
    bool waitForRetry(std::chrono::milliseconds delay);
    static int interruptCallback(void* opaque);

    SourceConfig config_;
    SourceSink* sink_ = nullptr;
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex waitMutex_;
    std::condition_variable waitCv_;

    // Watchdog deadline for blocking FFmpeg calls (checked by the interrupt callback).
    std::atomic<int64_t> ioDeadlineMs_{0};

    std::string lastError_;  // Why the last session ended / failed to open.

    // Timeline continuity across sessions.
    TimeUs lastOutputUs_ = -1;
    std::chrono::steady_clock::time_point lastOutputWall_{};

    PictureBufferPool pool_;
};

} // namespace opticmos
