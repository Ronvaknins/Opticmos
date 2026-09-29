#include "core/Engine.h"

#include "core/FileNaming.h"
#include "core/Log.h"
#include "core/Platform.h"

#include <set>

namespace opticmos {

Engine::Engine() {
    housekeeper_ = std::thread([this] { housekeeping(); });
}

Engine::~Engine() { shutdown(); }

Channel* Engine::addChannel(const ChannelConfig& config) {
    auto ch = std::make_unique<Channel>(config);
    Channel* raw = ch.get();
    std::lock_guard lock(mutex_);
    channels_.push_back(std::move(ch));
    return raw;
}

void Engine::removeChannel(const std::string& id) {
    std::unique_ptr<Channel> victim;
    {
        std::lock_guard lock(mutex_);
        auto it = std::find_if(channels_.begin(), channels_.end(), [&](auto& c) { return c->id() == id; });
        if (it == channels_.end()) return;
        victim = std::move(*it);
        channels_.erase(it);
    }
    victim.reset();  // Stops input, finalizes any recording.
}

Channel* Engine::find(const std::string& id) const {
    std::lock_guard lock(mutex_);
    for (auto& c : channels_)
        if (c->id() == id) return c.get();
    return nullptr;
}

std::vector<Channel*> Engine::channels() const {
    std::lock_guard lock(mutex_);
    std::vector<Channel*> out;
    for (auto& c : channels_) out.push_back(c.get());
    return out;
}

void Engine::startAllInputs() {
    for (Channel* c : channels())
        if (c->config().autoStartInput) c->startInput();
}

int Engine::recordAll() {
    int started = 0;
    for (Channel* c : channels()) {
        if (c->isRecording()) continue;
        if (!c->inputRunning()) continue;
        if (c->startRecording()) ++started;
    }
    return started;
}

void Engine::stopAllRecordings() {
    for (Channel* c : channels()) c->stopRecording();
}

bool Engine::anyRecording() const {
    for (Channel* c : channels())
        if (c->isRecording()) return true;
    return false;
}

bool Engine::anyFinalizing() const {
    for (Channel* c : channels())
        if (c->isFinalizing()) return true;
    return false;
}

void Engine::shutdown() {
    {
        std::lock_guard lock(wakeMutex_);
        if (stop_) return;
        stop_ = true;
    }
    wake_.notify_all();
    if (housekeeper_.joinable()) housekeeper_.join();

    std::vector<std::unique_ptr<Channel>> all;
    {
        std::lock_guard lock(mutex_);
        all = std::move(channels_);
    }
    for (auto& c : all) c->stopRecording();
    all.clear();  // Channel destructors wait for finalization.
    logInfo("engine", "Shutdown complete");
}

void Engine::housekeeping() {
    platform::configureCurrentThread("opticmos-housekeeping", platform::ThreadRole::Background);
    std::set<std::string> warned;
    while (true) {
        {
            std::unique_lock lock(wakeMutex_);
            if (wake_.wait_for(lock, std::chrono::seconds(5), [&] { return stop_; })) return;
        }
        for (Channel* c : channels()) {
            if (!c->isRecording()) continue;
            const ChannelConfig cfg = c->config();
            const int64_t freeBytes = platform::freeDiskBytes(utf8Path(cfg.output.directory));
            if (freeBytes < 0) continue;
            if (freeBytes < stopFreeBytes) {
                logError("engine", "[{}] Output drive almost full ({:.2f} GB free): stopping recording", cfg.name,
                         static_cast<double>(freeBytes) / (1 << 30));
                c->stopRecording();
            } else if (freeBytes < warnFreeBytes) {
                if (warned.insert(cfg.id).second)
                    logWarn("engine", "[{}] Output drive is running low: {:.1f} GB free", cfg.name,
                            static_cast<double>(freeBytes) / (1 << 30));
            } else {
                warned.erase(cfg.id);
            }
        }
    }
}

} // namespace opticmos
