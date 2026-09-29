#include "core/Log.h"

#include <atomic>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <vector>

namespace opticmos {

namespace {

struct LogState {
    std::mutex mutex;
    std::vector<std::pair<int, LogSink>> sinks;
    int nextSinkId = 1;
    std::ofstream file;
    std::filesystem::path filePath;
    std::filesystem::path fileDir;
    int fileDay = -1;
    bool console = false;
};

LogState& state() {
    static LogState s;
    return s;
}

std::atomic<LogLevel> g_level{LogLevel::Info};

std::tm localTime(std::time_t t) {
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

// Caller holds the state mutex.
void rotateFileIfNeeded(LogState& s, const std::tm& now) {
    if (s.fileDir.empty() || now.tm_yday == s.fileDay) return;
    char name[64];
    std::snprintf(name, sizeof(name), "opticmos_%04d%02d%02d.log", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday);
    s.file.close();
    s.filePath = s.fileDir / name;
    s.file.open(s.filePath, std::ios::out | std::ios::app);
    s.fileDay = now.tm_yday;
}

std::string formatLine(const LogRecord& r, const std::tm& tm) {
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(r.time.time_since_epoch()).count() % 1000;
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d.%03d", tm.tm_year + 1900, tm.tm_mon + 1,
                  tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<int>(ms));
    return std::format("{} {:<5} [{}] {}\n", stamp, toString(r.level), r.category, r.message);
}

} // namespace

const char* toString(LogLevel level) {
    switch (level) {
    case LogLevel::Trace: return "TRACE";
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warn: return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "?";
}

void Log::setLevel(LogLevel level) { g_level = level; }
LogLevel Log::level() { return g_level; }

int Log::addSink(LogSink sink) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    int id = s.nextSinkId++;
    s.sinks.emplace_back(id, std::move(sink));
    return id;
}

void Log::removeSink(int id) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    std::erase_if(s.sinks, [id](const auto& p) { return p.first == id; });
}

bool Log::openFile(const std::filesystem::path& dir) {
    auto& s = state();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::lock_guard lock(s.mutex);
    s.fileDir = dir;
    s.fileDay = -1;
    rotateFileIfNeeded(s, localTime(std::time(nullptr)));
    return s.file.is_open();
}

std::filesystem::path Log::filePath() {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    return s.filePath;
}

void Log::setConsoleOutput(bool on) {
    auto& s = state();
    std::lock_guard lock(s.mutex);
    s.console = on;
}

void Log::write(LogLevel level, std::string_view category, std::string message) {
    if (level < g_level) return;
    LogRecord rec{std::chrono::system_clock::now(), level, std::string(category), std::move(message)};
    const std::tm tm = localTime(std::chrono::system_clock::to_time_t(rec.time));

    auto& s = state();
    std::lock_guard lock(s.mutex);
    if (s.console || !s.fileDir.empty()) {
        const std::string line = formatLine(rec, tm);
        if (s.console) {
            std::fputs(line.c_str(), stderr);
        }
        if (!s.fileDir.empty()) {
            rotateFileIfNeeded(s, tm);
            if (s.file.is_open()) {
                s.file << line;
                if (level >= LogLevel::Warn) s.file.flush();
            }
        }
    }
    for (auto& [id, sink] : s.sinks) sink(rec);
}

} // namespace opticmos
