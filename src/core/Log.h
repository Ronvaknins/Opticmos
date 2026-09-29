#pragma once

#include <chrono>
#include <filesystem>
#include <format>
#include <functional>
#include <string>
#include <string_view>

namespace opticmos {

enum class LogLevel { Trace, Debug, Info, Warn, Error };

const char* toString(LogLevel level);

struct LogRecord {
    std::chrono::system_clock::time_point time;
    LogLevel level = LogLevel::Info;
    std::string category;
    std::string message;
};

using LogSink = std::function<void(const LogRecord&)>;

// Process-wide, thread-safe logger. Sinks are invoked synchronously on the
// logging thread, so they must be cheap and must not log themselves.
class Log {
public:
    static void setLevel(LogLevel level);
    static LogLevel level();
    static bool enabled(LogLevel level) { return level >= Log::level(); }

    static int addSink(LogSink sink);
    static void removeSink(int id);

    // Writes to <dir>/opticmos_YYYYMMDD.log (appending). Warnings and errors are
    // flushed immediately so they survive a crash.
    static bool openFile(const std::filesystem::path& dir);
    static std::filesystem::path filePath();

    // Mirror log lines to stderr (used by the CLI).
    static void setConsoleOutput(bool on);

    static void write(LogLevel level, std::string_view category, std::string message);
};

template <class... Args>
void logTrace(std::string_view cat, std::format_string<Args...> fmt, Args&&... args) {
    if (Log::enabled(LogLevel::Trace)) Log::write(LogLevel::Trace, cat, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void logDebug(std::string_view cat, std::format_string<Args...> fmt, Args&&... args) {
    if (Log::enabled(LogLevel::Debug)) Log::write(LogLevel::Debug, cat, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void logInfo(std::string_view cat, std::format_string<Args...> fmt, Args&&... args) {
    if (Log::enabled(LogLevel::Info)) Log::write(LogLevel::Info, cat, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void logWarn(std::string_view cat, std::format_string<Args...> fmt, Args&&... args) {
    if (Log::enabled(LogLevel::Warn)) Log::write(LogLevel::Warn, cat, std::format(fmt, std::forward<Args>(args)...));
}
template <class... Args>
void logError(std::string_view cat, std::format_string<Args...> fmt, Args&&... args) {
    Log::write(LogLevel::Error, cat, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace opticmos
