#include "core/FileNaming.h"

#include <ctime>
#include <format>

namespace opticmos {

namespace {

std::tm toLocal(std::chrono::system_clock::time_point tp) {
    std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

} // namespace

std::string sanitizeFileName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char ch : name) {
        const bool invalid = ch < 32 || ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '/' || ch == '\\' ||
                             ch == '|' || ch == '?' || ch == '*';
        out.push_back(invalid ? '_' : static_cast<char>(ch));
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty()) out = "recording";
    return out;
}

std::string expandFilenameTemplate(const std::string& tmpl, const std::string& channelName, int segment,
                                   std::chrono::system_clock::time_point when) {
    const std::tm tm = toLocal(when);
    std::string out;
    for (size_t i = 0; i < tmpl.size();) {
        if (tmpl[i] == '{') {
            size_t close = tmpl.find('}', i);
            if (close != std::string::npos) {
                const std::string key = tmpl.substr(i + 1, close - i - 1);
                std::string value;
                bool known = true;
                if (key == "channel") value = channelName;
                else if (key == "date") value = std::format("{:04}-{:02}-{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
                else if (key == "time") value = std::format("{:02}-{:02}-{:02}", tm.tm_hour, tm.tm_min, tm.tm_sec);
                else if (key == "yyyy") value = std::format("{:04}", tm.tm_year + 1900);
                else if (key == "MM") value = std::format("{:02}", tm.tm_mon + 1);
                else if (key == "dd") value = std::format("{:02}", tm.tm_mday);
                else if (key == "HH") value = std::format("{:02}", tm.tm_hour);
                else if (key == "mm") value = std::format("{:02}", tm.tm_min);
                else if (key == "ss") value = std::format("{:02}", tm.tm_sec);
                else if (key == "seg") value = std::format("{:03}", segment);
                else known = false;
                if (known) {
                    out += value;
                    i = close + 1;
                    continue;
                }
            }
        }
        out.push_back(tmpl[i++]);
    }
    return sanitizeFileName(out);
}

std::filesystem::path makeUniqueOutputPath(const std::filesystem::path& dir, const std::string& tmpl,
                                           const std::string& channelName, int segment,
                                           std::chrono::system_clock::time_point when, const std::string& ext) {
    std::string base = expandFilenameTemplate(tmpl.empty() ? "{channel}_{date}_{time}" : tmpl, channelName, segment, when);
    // Segments need distinct names even when the template has no {seg} token.
    if (segment > 1 && tmpl.find("{seg}") == std::string::npos) base += std::format("_{:03}", segment);

    std::filesystem::path candidate = dir / utf8Path(base + ext);
    std::error_code ec;
    for (int n = 2; std::filesystem::exists(candidate, ec) && n < 10000; ++n)
        candidate = dir / utf8Path(std::format("{}_{}{}", base, n, ext));
    return candidate;
}

} // namespace opticmos
