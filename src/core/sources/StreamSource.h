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
//
// A network thread reads packets into a buffer and a decode thread consumes
// them. Inputs that deliver in bursts (HLS/DASH segments, HTTP, files) are
// played out from that buffer at their real frame rate, so the preview is
// smooth and recorders are never flooded; real-time protocols pass through.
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
    void readLoop(Session& s);    // network thread: packets into the session buffer
    void decodeLoop(Session& s);  // decode thread: decode, pace, deliver
    void emitVideo(Session& s, AVFrame* decoded);
    void emitAudio(Session& s, AVFrame* decoded);
    TimeUs mapTimestamp(Session& s, int64_t ts, AVRational tb);
    void pace(Session& s, TimeUs pts, TimeUs frameDurationUs);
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

    // Timeline continuity across sessions (decode thread only).
    TimeUs lastOutputUs_ = -1;
    std::chrono::steady_clock::time_point lastOutputWall_{};

    PictureBufferPool pool_;
};

} // namespace opticmos
