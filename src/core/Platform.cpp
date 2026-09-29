#include "core/Platform.h"

#include "core/Log.h"

#include <atomic>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#include <avrt.h>
#include <dbghelp.h>
#include <timeapi.h>
#endif

namespace opticmos::platform {

#ifdef _WIN32

std::wstring toWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

std::string toUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    return out;
}

void configureCurrentThread(const char* name, ThreadRole role) {
    SetThreadDescription(GetCurrentThread(), toWide(name).c_str());
    switch (role) {
    case ThreadRole::Capture: {
        // MMCSS gives the thread real-time-ish priority without starving the system.
        DWORD taskIndex = 0;
        if (!AvSetMmThreadCharacteristicsW(L"Capture", &taskIndex))
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        break;
    }
    case ThreadRole::Encode:
    case ThreadRole::Write: SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL); break;
    case ThreadRole::Preview: SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); break;
    case ThreadRole::Background: break;
    }
}

namespace {
std::mutex g_awakeMutex;
int g_awakeCount = 0;
HANDLE g_powerRequest = nullptr;
} // namespace

// SetThreadExecutionState is tied to the calling thread's lifetime, so use a
// process-wide power request instead.
void acquireKeepAwake() {
    std::lock_guard lock(g_awakeMutex);
    if (g_awakeCount++ > 0) return;
    if (!g_powerRequest) {
        REASON_CONTEXT reason{POWER_REQUEST_CONTEXT_VERSION, POWER_REQUEST_CONTEXT_SIMPLE_STRING, {}};
        reason.Reason.SimpleReasonString = const_cast<wchar_t*>(L"Opticmos is recording");
        g_powerRequest = PowerCreateRequest(&reason);
        if (g_powerRequest == INVALID_HANDLE_VALUE) g_powerRequest = nullptr;
    }
    if (g_powerRequest && PowerSetRequest(g_powerRequest, PowerRequestSystemRequired))
        logInfo("platform", "Recording active: system sleep blocked");
}

void releaseKeepAwake() {
    std::lock_guard lock(g_awakeMutex);
    if (g_awakeCount == 0 || --g_awakeCount > 0) return;
    if (g_powerRequest) {
        PowerClearRequest(g_powerRequest, PowerRequestSystemRequired);
        logInfo("platform", "No active recordings: system sleep allowed");
    }
}

HighResolutionTimer::HighResolutionTimer() { timeBeginPeriod(1); }
HighResolutionTimer::~HighResolutionTimer() { timeEndPeriod(1); }

namespace {

std::wstring g_dumpDir;

LONG WINAPI crashFilter(EXCEPTION_POINTERS* info) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[MAX_PATH];
    swprintf_s(name, L"%s\\opticmos_crash_%04d%02d%02d_%02d%02d%02d_%lu.dmp", g_dumpDir.c_str(), st.wYear, st.wMonth,
               st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
    HANDLE file = CreateFileW(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
        auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory |
                                               MiniDumpWithUnloadedModules);
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, &mei, nullptr, nullptr);
        CloseHandle(file);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void installCrashHandler(const std::filesystem::path& dumpDir) {
    std::error_code ec;
    std::filesystem::create_directories(dumpDir, ec);
    g_dumpDir = dumpDir.wstring();
    SetUnhandledExceptionFilter(crashFilter);
}

#else // !_WIN32

std::wstring toWide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
std::string toUtf8(const std::wstring& w) { return std::string(w.begin(), w.end()); }
void configureCurrentThread(const char*, ThreadRole) {}
void acquireKeepAwake() {}
void releaseKeepAwake() {}
HighResolutionTimer::HighResolutionTimer() = default;
HighResolutionTimer::~HighResolutionTimer() = default;
void installCrashHandler(const std::filesystem::path&) {}

#endif

int64_t freeDiskBytes(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::path p = path;
    while (!p.empty() && !std::filesystem::exists(p, ec)) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    if (p.empty()) return -1;
    auto info = std::filesystem::space(p, ec);
    if (ec) return -1;
    return static_cast<int64_t>(info.available);
}

} // namespace opticmos::platform
