#pragma once

#include "core/Channel.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace opticmos {

// Owns all channels and runs housekeeping: watches free disk space on every
// recording's output drive and stops a recording cleanly before the disk is
// full (a finalized file beats a truncated one).
class Engine {
public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    Channel* addChannel(const ChannelConfig& config);
    void removeChannel(const std::string& id);
    Channel* find(const std::string& id) const;
    std::vector<Channel*> channels() const;

    void startAllInputs();
    int recordAll();  // returns number of channels that started
    void stopAllRecordings();
    bool anyRecording() const;
    bool anyFinalizing() const;

    // Stops recordings and inputs and waits until every file is finalized.
    void shutdown();

    int64_t warnFreeBytes = 20LL << 30;
    int64_t stopFreeBytes = 1LL << 30;

private:
    void housekeeping();

    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<Channel>> channels_;
    std::thread housekeeper_;
    std::mutex wakeMutex_;
    std::condition_variable wake_;
    bool stop_ = false;
};

} // namespace opticmos
