#include "core/sources/Source.h"

#include "core/sources/StreamSource.h"
#include "core/sources/TestPatternSource.h"
#ifdef OPTICMOS_HAS_DECKLINK
#include "core/sources/DeckLinkSource.h"
#endif

namespace opticmos {

const char* toString(SourceState s) {
    switch (s) {
    case SourceState::Stopped: return "Stopped";
    case SourceState::Starting: return "Starting";
    case SourceState::Running: return "Running";
    case SourceState::NoSignal: return "No signal";
    case SourceState::Reconnecting: return "Reconnecting";
    case SourceState::Error: return "Error";
    }
    return "";
}

std::unique_ptr<Source> createSource(const SourceConfig& config) {
    switch (config.type) {
    case SourceType::TestPattern: return std::make_unique<TestPatternSource>(config);
    case SourceType::Stream: return std::make_unique<StreamSource>(config);
    case SourceType::DeckLink:
#ifdef OPTICMOS_HAS_DECKLINK
        return std::make_unique<DeckLinkSource>(config);
#else
        return nullptr;
#endif
    }
    return nullptr;
}

} // namespace opticmos
