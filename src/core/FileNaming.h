#pragma once

#include <chrono>
#include <filesystem>
#include <string>

namespace opticmos {

// std::string in Opticmos is always UTF-8; these convert to/from paths without
// going through the ANSI code page.
inline std::filesystem::path utf8Path(const std::string& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}
inline std::string pathUtf8(const std::filesystem::path& p) {
    const std::u8string u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

// Expands a filename template. Supported tokens:
//   {channel}  channel name          {date}  YYYY-MM-DD      {time}  HH-MM-SS
//   {yyyy} {MM} {dd} {HH} {mm} {ss}  date/time components
//   {seg}      segment number, 3 digits (001, 002, ...)
// Characters that are invalid in Windows file names are replaced by '_'.
std::string expandFilenameTemplate(const std::string& tmpl, const std::string& channelName, int segment,
                                   std::chrono::system_clock::time_point when);

// Replaces characters that are not allowed in file names and trims trailing
// dots/spaces (which Windows silently strips).
std::string sanitizeFileName(const std::string& name);

// Builds <dir>/<expanded template><ext>, appending _2, _3, ... if a file with
// that name already exists so a recording never overwrites another.
std::filesystem::path makeUniqueOutputPath(const std::filesystem::path& dir, const std::string& tmpl,
                                           const std::string& channelName, int segment,
                                           std::chrono::system_clock::time_point when, const std::string& ext);

} // namespace opticmos
