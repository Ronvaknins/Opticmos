#include "core/sources/DeckLinkDevices.h"

#include "core/Log.h"

#ifdef OPTICMOS_HAS_DECKLINK
#include "core/sources/DeckLinkCommon.h"
#endif

namespace opticmos {

std::string fourccToString(uint32_t v) {
    std::string s(4, ' ');
    s[0] = static_cast<char>((v >> 24) & 0xFF);
    s[1] = static_cast<char>((v >> 16) & 0xFF);
    s[2] = static_cast<char>((v >> 8) & 0xFF);
    s[3] = static_cast<char>(v & 0xFF);
    return s;
}

uint32_t stringToFourcc(const std::string& s) {
    if (s.size() != 4) return 0;
    return (static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8) | static_cast<uint32_t>(static_cast<uint8_t>(s[3]));
}

#ifdef OPTICMOS_HAS_DECKLINK

using namespace decklink;

bool deckLinkSupportCompiled() { return true; }

std::string deckLinkDriverStatus() {
    if (!createIterator()) return "Blackmagic Desktop Video driver is not installed";
    return {};
}

std::vector<DeckLinkDeviceInfo> enumerateDeckLinkDevices() {
    std::vector<DeckLinkDeviceInfo> out;
    ComPtr<IDeckLinkIterator> it = createIterator();
    if (!it) return out;

    ComPtr<IDeckLink> device;
    int index = 0;
    while (it->Next(device.ReleaseAndGetAddressOf()) == S_OK) {
        DeckLinkDeviceInfo info;
        info.index = index++;
        BSTR name = nullptr;
        if (SUCCEEDED(device->GetDisplayName(&name))) info.displayName = takeBstr(name);
        if (SUCCEEDED(device->GetModelName(&name))) info.modelName = takeBstr(name);

        ComPtr<IDeckLinkProfileAttributes> attrs;
        if (SUCCEEDED(device.As(&attrs))) {
            LONGLONG v = 0;
            BOOL flag = FALSE;
            if (SUCCEEDED(attrs->GetInt(BMDDeckLinkVideoIOSupport, &v)) && !(v & bmdDeviceSupportsCapture)) {
                logDebug("decklink", "{} has no capture capability, skipped", info.displayName);
                continue;
            }
            if (SUCCEEDED(attrs->GetInt(BMDDeckLinkPersistentID, &v))) info.persistentId = v;
            if (SUCCEEDED(attrs->GetFlag(BMDDeckLinkSupportsInputFormatDetection, &flag))) info.supportsFormatDetection = flag;
            if (SUCCEEDED(attrs->GetInt(BMDDeckLinkMaximumAudioChannels, &v))) info.maxAudioChannels = static_cast<int>(v);
        }

        ComPtr<IDeckLinkInput> input;
        if (SUCCEEDED(device.As(&input))) {
            ComPtr<IDeckLinkDisplayModeIterator> modes;
            if (SUCCEEDED(input->GetDisplayModeIterator(&modes))) {
                ComPtr<IDeckLinkDisplayMode> mode;
                while (modes->Next(mode.ReleaseAndGetAddressOf()) == S_OK) {
                    DeckLinkMode m;
                    m.fourcc = fourccToString(static_cast<uint32_t>(mode->GetDisplayMode()));
                    if (SUCCEEDED(mode->GetName(&name))) m.name = takeBstr(name);
                    m.width = static_cast<int>(mode->GetWidth());
                    m.height = static_cast<int>(mode->GetHeight());
                    m.frameRate = frameRateOf(mode.Get());
                    m.fieldOrder = fieldOrderOf(mode.Get());
                    info.modes.push_back(std::move(m));
                }
            }
        }
        out.push_back(std::move(info));
    }
    return out;
}

#else

bool deckLinkSupportCompiled() { return false; }
std::string deckLinkDriverStatus() { return "This build of Opticmos has no DeckLink support"; }
std::vector<DeckLinkDeviceInfo> enumerateDeckLinkDevices() { return {}; }

#endif

} // namespace opticmos
