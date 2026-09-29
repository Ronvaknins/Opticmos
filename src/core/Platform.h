#pragma once

// OS integration used for reliability: thread naming and scheduling, keeping
// the machine awake while recording, 1 ms timer resolution and crash dumps.

#include <cstdint>
#include <filesystem>
#include <string>

namespace opticmos::platform {

enum class ThreadRole { Capture, Encode, Write, Preview, Background };

// Names the calling thread (visible in debuggers and crash dumps) and applies a
// scheduling class suited to its role (MMCSS "Capture" for capture threads).
void configureCurrentThread(const char* name, ThreadRole role);

// Reference-counted: the system stays awake while any recorder holds a token.
void acquireKeepAwake();
void releaseKeepAwake();

// RAII 1 ms system timer resolution (for accurately paced generators).
class HighResolutionTimer {
public:
    HighResolutionTimer();
    ~HighResolutionTimer();
    HighResolutionTimer(const HighResolutionTimer&) = delete;
    HighResolutionTimer& operator=(const HighResolutionTimer&) = delete;
};

// Writes a minidump to `dumpDir` when the process crashes.
void installCrashHandler(const std::filesystem::path& dumpDir);

// Free bytes available to the current user on the volume holding `path`
// (or the nearest existing parent). Returns -1 when unknown.
int64_t freeDiskBytes(const std::filesystem::path& path);

// Local-codepage-safe conversions for Windows APIs.
std::wstring toWide(const std::string& utf8);
std::string toUtf8(const std::wstring& wide);

} // namespace opticmos::platform
