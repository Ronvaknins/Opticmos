#pragma once

// Internal helpers shared by DeckLink discovery and capture (Windows / COM).

#include "core/Media.h"
#include "core/Platform.h"

// The MIDL output uses the COM `interface` keyword before including any COM
// header, which WIN32_LEAN_AND_MEAN would otherwise leave undefined.
#include <windows.h>
#include <objbase.h>

#include <DeckLinkAPI_h.h>
#include <wrl/client.h>

#include <string>

namespace opticmos::decklink {

using Microsoft::WRL::ComPtr;

// Takes ownership of a BSTR returned by the DeckLink API.
inline std::string takeBstr(BSTR s) {
    if (!s) return {};
    std::string out = platform::toUtf8(std::wstring(s, SysStringLen(s)));
    SysFreeString(s);
    return out;
}

// Initializes COM for the calling thread if nobody has yet. Qt's GUI thread is
// already an STA, which is fine: the DeckLink classes are registered "Both".
inline void ensureComInitialized() {
    thread_local bool done = false;
    if (done) return;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    (void)hr;  // S_OK, S_FALSE or RPC_E_CHANGED_MODE are all usable.
    done = true;
}

inline ComPtr<IDeckLinkIterator> createIterator() {
    ensureComInitialized();
    ComPtr<IDeckLinkIterator> it;
    if (FAILED(CoCreateInstance(CLSID_CDeckLinkIterator, nullptr, CLSCTX_ALL, IID_IDeckLinkIterator,
                                reinterpret_cast<void**>(it.GetAddressOf()))))
        return nullptr;
    return it;
}

inline Rational frameRateOf(IDeckLinkDisplayMode* mode) {
    BMDTimeValue duration = 0;
    BMDTimeScale scale = 0;
    if (FAILED(mode->GetFrameRate(&duration, &scale)) || duration <= 0 || scale <= 0) return {};
    int num = 0, den = 0;
    av_reduce(&num, &den, scale, duration, 1 << 30);
    return Rational{num, den};
}

inline FieldOrder fieldOrderOf(IDeckLinkDisplayMode* mode) {
    switch (mode->GetFieldDominance()) {
    case bmdUpperFieldFirst: return FieldOrder::TopFieldFirst;
    case bmdLowerFieldFirst: return FieldOrder::BottomFieldFirst;
    default: return FieldOrder::Progressive;
    }
}

} // namespace opticmos::decklink
