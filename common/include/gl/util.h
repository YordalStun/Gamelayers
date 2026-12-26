#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace gl {

namespace fs = std::filesystem;

int64_t steady_ms();                     // monotonic milliseconds
int64_t unix_ms();                       // wall clock, ms since 1970 UTC
std::string utc_iso(int64_t unix_ms);    // "2026-12-20T21:14:03Z"
std::string local_stamp(int64_t unix_ms);  // "2026-12-20_2114" (local time), for folder names
std::optional<int64_t> parse_utc_iso(std::string_view s);

// Write to a temp file then rename over the target, so readers never see half a file.
bool atomic_write(const fs::path& path, std::string_view content, std::string* err = nullptr);
std::optional<std::string> read_file(const fs::path& path);

// The app was called Game Layers up to build 104. Brings a folder it left behind (`old`) to where it
// belongs now (`now`): the whole folder if `now` isn't there yet, otherwise whatever `now` doesn't have.
// Nothing is copied, overwritten or deleted. Returns the folder to use: `now`, or still `old` when it
// couldn't be moved (a file in it is open), so the next start can try again. `key` is the file or
// folder in it that matters most, if there is one.
fs::path take_over_folder(const fs::path& old, const fs::path& now, const fs::path& key = {});

std::string to_lower(std::string s);
std::string trim(std::string s);
std::string safe_utf8(std::string_view s);  // whatever a game wrote, as proper UTF-8: wrong bytes become ?
std::string format_duration(int64_t ms);  // "1:02:03" or "42:10"
std::string format_bytes(uint64_t bytes); // "3.1 GB"
std::string random_hex(size_t bytes);     // from std::random_device

#ifdef _WIN32
std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);
#endif

}  // namespace gl
