#pragma once

// Blackmagic DeckLink discovery. Available in every build; returns nothing
// when Opticmos was built without DeckLink support or no driver is installed.

#include "core/Media.h"

#include <cstdint>
#include <string>
#include <vector>

namespace opticmos {

struct DeckLinkMode {
    std::string fourcc;         // BMDDisplayMode as text, e.g. "Hi50"
    std::string name;           // Driver-provided name, e.g. "1080i50"
    int width = 0;
    int height = 0;
    Rational frameRate;
    FieldOrder fieldOrder = FieldOrder::Progressive;
};

struct DeckLinkDeviceInfo {
    int index = 0;
    int64_t persistentId = 0;
    std::string displayName;
    std::string modelName;
    bool supportsFormatDetection = false;
    int maxAudioChannels = 2;
    std::vector<DeckLinkMode> modes;
};

bool deckLinkSupportCompiled();

// Returns an empty string if the Desktop Video driver is usable, otherwise why not.
std::string deckLinkDriverStatus();

std::vector<DeckLinkDeviceInfo> enumerateDeckLinkDevices();

std::string fourccToString(uint32_t v);
uint32_t stringToFourcc(const std::string& s);

} // namespace opticmos
