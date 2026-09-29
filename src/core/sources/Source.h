#pragma once

#include "core/Config.h"
#include "core/Media.h"

#include <memory>
#include <string>

namespace opticmos {

enum class SourceState { Stopped, Starting, Running, NoSignal, Reconnecting, Error };

const char* toString(SourceState s);

// Receives media from a source. Called on the source's own real-time thread:
// implementations must return quickly and never block on I/O.
class SourceSink {
public:
    virtual ~SourceSink() = default;
    virtual void onVideoFrame(VideoFramePtr frame) = 0;
    virtual void onAudioFrame(AudioFramePtr frame) = 0;
    virtual void onSourceState(SourceState state, const std::string& message) = 0;
};

// A live input. start() returns quickly; capture runs on internal threads and
// recovers from transient failures (signal loss, network drops) on its own.
class Source {
public:
    virtual ~Source() = default;
    virtual bool start(SourceSink* sink) = 0;
    virtual void stop() = 0;
    virtual std::string description() const = 0;
};

std::unique_ptr<Source> createSource(const SourceConfig& config);

} // namespace opticmos
