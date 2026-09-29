#pragma once

#include "core/sources/Source.h"

#include <atomic>
#include <memory>
#include <mutex>

namespace opticmos {

// Captures video, embedded audio (2/8/16 channels) and RP188/VITC timecode
// from a Blackmagic DeckLink input. Follows the incoming signal automatically
// on cards with input format detection.
class DeckLinkSource final : public Source {
public:
    explicit DeckLinkSource(const SourceConfig& config);
    ~DeckLinkSource() override;

    bool start(SourceSink* sink) override;
    void stop() override;
    std::string description() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace opticmos
