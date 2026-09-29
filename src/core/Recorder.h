#pragma once

#include "core/BoundedQueue.h"
#include "core/Config.h"
#include "core/Media.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace opticmos {

enum class RecorderState { WaitingForVideo, Recording, Finalizing, Finished, Failed };

const char* toString(RecorderState s);

struct RecorderStats {
    RecorderState state = RecorderState::WaitingForVideo;
    int64_t framesWritten = 0;     // Encoded video frames, including duplicates.
    int64_t framesDropped = 0;     // Input queue overflow (encoder could not keep up).
    int64_t framesDuplicated = 0;  // Inserted to fill timeline gaps (signal/network drop-outs).
    int64_t framesSkipped = 0;     // Arrived late for their slot on the timeline.
    int64_t bytesWritten = 0;
    double durationSec = 0.0;      // Recorded media duration, all segments.
    double averageBitrateKbps = 0.0;
    int queuedFrames = 0;
    int queueCapacity = 0;
    int segment = 0;
    std::string currentFile;
    std::string startTimecode;
    std::string videoDescription; // "1920x1080i50 -> HEVC NVENC 50 Mb/s"
    std::string error;
};

// Encodes and writes one channel's recording. Frames are pushed from the
// capture thread (never blocking), encoded on an encoder thread and written by
// a writer thread, so slow storage delays the encoder, never the capture.
//
// Output is constant frame rate: frames are placed on a timeline derived from
// source timestamps; gaps are filled by repeating the previous frame and late
// frames are skipped, which keeps audio and video in sync through drop-outs.
class Recorder {
public:
    Recorder(ChannelConfig config);
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    void start();
    void pushVideo(const VideoFramePtr& frame);
    void pushAudio(const AudioFramePtr& frame);

    // Finishes asynchronously: everything already captured is encoded and the
    // files are finalized. Poll finished() or call waitFinished().
    void requestStop();
    bool finished() const;
    void waitFinished();

    RecorderStats stats() const;
    std::vector<std::filesystem::path> files() const;

private:
    struct Segment;
    struct OutputFile;
    struct WriteCommand;
    using MediaItem = std::variant<VideoFramePtr, AudioFramePtr>;

    void encodeLoop();
    void writeLoop();

    void handleVideo(const VideoFrame& frame);
    void handleAudio(const AudioFrame& frame);
    bool openSegment(const VideoFrame& first);
    void finishSegment();
    bool openVideoEncoder(Segment& seg, const VideoFormat& in);
    bool openAudioTracks(Segment& seg);
    bool convertVideo(Segment& seg, const VideoFrame& in, FramePtr& out);
    void encodeVideo(Segment& seg, AVFrame* frame);
    void writeAudio(Segment& seg, const std::vector<const int32_t*>& planes, int samples);
    void encodeAudioTrack(Segment& seg, size_t track, bool flush);
    void sendPacket(Segment& seg, AVPacket* pkt, AVCodecContext* enc, AVStream* st);
    std::string chooseTimecode(const VideoFrame& first, Rational rate) const;
    void fail(const std::string& message);

    ChannelConfig config_;
    std::atomic<bool> started_{false};
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> finished_{false};
    std::atomic<bool> failed_{false};
    std::atomic<RecorderState> state_{RecorderState::WaitingForVideo};

    BoundedQueue<MediaItem> input_;
    std::atomic<int> queuedVideo_{0};
    std::atomic<int> maxQueuedVideo_{0};
    BoundedQueue<std::unique_ptr<WriteCommand>> writeQueue_;
    std::atomic<int64_t> queuedWriteBytes_{0};

    std::thread encodeThread_;
    std::thread writeThread_;

    std::unique_ptr<Segment> segment_;
    int segmentCount_ = 0;

    // Stage-1 audio conversion (any format -> S32 planar 48 kHz).
    SwrPtr swr_;
    AudioFormat swrIn_;
    std::vector<uint8_t*> swrOut_;
    int swrOutCapacity_ = 0;

    // Statistics.
    std::atomic<int64_t> framesWritten_{0};
    std::atomic<int64_t> framesDropped_{0};
    std::atomic<int64_t> framesDuplicated_{0};
    std::atomic<int64_t> framesSkipped_{0};
    std::atomic<int64_t> bytesWrittenClosed_{0};  // bytes of finalized files
    std::atomic<int64_t> bytesWrittenCurrent_{0}; // bytes of the open file
    std::atomic<int64_t> durationFramesClosed_{0};
    std::atomic<int64_t> durationUsClosed_{0};
    std::atomic<int64_t> segmentDurationUs_{0};
    mutable std::mutex infoMutex_;
    std::string currentFile_;
    std::string startTimecode_;
    std::string videoDescription_;
    std::string error_;
    std::vector<std::filesystem::path> files_;
};

} // namespace opticmos
