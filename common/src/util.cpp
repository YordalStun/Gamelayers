#include "gl/util.h"
#include <chrono>
#include <cstdio>
#include <ctime>
#include <format>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace gl {

int64_t steady_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
int64_t unix_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

static std::tm to_tm(int64_t ms, bool utc) {
  std::time_t t = static_cast<std::time_t>(ms / 1000);
  std::tm tm{};
#ifdef _WIN32
  utc ? gmtime_s(&tm, &t) : localtime_s(&tm, &t);
#else
  utc ? gmtime_r(&t, &tm) : localtime_r(&t, &tm);
#endif
  return tm;
}

std::string utc_iso(int64_t ms) {
  std::tm tm = to_tm(ms, true);
  return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                     tm.tm_hour, tm.tm_min, tm.tm_sec);
}

std::string local_stamp(int64_t ms) {
  std::tm tm = to_tm(ms, false);
  return std::format("{:04}-{:02}-{:02}_{:02}{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

std::optional<int64_t> parse_utc_iso(std::string_view s) {
  int Y, M, D, h, m, sec;
  std::string str(s);
  if (std::sscanf(str.c_str(), "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) return std::nullopt;
  if (M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 60) return std::nullopt;
  int64_t days = days_from_civil(Y, static_cast<unsigned>(M), static_cast<unsigned>(D));
  return ((days * 24 + h) * 60 + m) * 60000LL + sec * 1000LL;
}

bool atomic_write(const fs::path& path, std::string_view content, std::string* err) {
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  fs::path tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) { if (err) *err = "cannot open " + tmp.string(); return false; }
    f.write(content.data(), static_cast<std::streamsize>(content.size()));
    f.flush();
    if (!f) { if (err) *err = "write failed " + tmp.string(); return false; }
  }
#ifdef _WIN32
  if (!MoveFileExW(tmp.wstring().c_str(), path.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    if (err) *err = std::format("rename failed ({})", GetLastError());
    return false;
  }
#else
  fs::rename(tmp, path, ec);
  if (ec) { if (err) *err = ec.message(); return false; }
#endif
  return true;
}

std::optional<std::string> read_file(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

fs::path take_over_folder(const fs::path& old, const fs::path& now, const fs::path& key) {
  std::error_code ec;
  if (!fs::is_directory(old, ec)) return now;
  // A virus scan or the search index can hold a file for a moment, and then nothing around it moves. Try for five seconds;
  // what still doesn't move stays where it is, and gets another chance the next time the app starts.
  int tries = 50;
  auto move = [&](const fs::path& from, const fs::path& to, std::error_code& e) {
    for (;; --tries) {
      fs::rename(from, to, e);
      if (!e || tries <= 0) return;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  };
  if (!fs::exists(now, ec)) {
    fs::create_directories(now.parent_path(), ec);
    if (!fs::is_directory(now.parent_path(), ec)) return old;
    move(old, now, ec);
    return ec ? old : now;
  }
  std::vector<fs::path> items;  // listed first: the folder changes while its contents move
  for (fs::directory_iterator it(old, ec), end; !ec && it != end; it.increment(ec)) items.push_back(it->path());
  for (auto& from : items) {
    const fs::path to = now / from.filename();
    std::error_code e;
    if (!fs::exists(to, e) && !e) move(from, to, e);
  }
  fs::remove(old, ec);  // only works once it's empty
  if (!key.empty() && !fs::exists(now / key, ec) && fs::exists(old / key, ec)) return old;
  return now;
}

std::string to_lower(std::string s) {
  for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

std::string safe_utf8(std::string_view s) {
  std::string o;
  o.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = (unsigned char)s[i];
    const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    bool ok = n && i + n <= s.size();
    for (size_t k = 1; ok && k < n; ++k) ok = ((unsigned char)s[i + k] & 0xC0) == 0x80;
    if (ok && n == 3) ok = !(c == 0xE0 && (unsigned char)s[i + 1] < 0xA0) && !(c == 0xED && (unsigned char)s[i + 1] >= 0xA0);
    if (ok && n == 4) ok = !(c == 0xF0 && (unsigned char)s[i + 1] < 0x90) && !(c == 0xF4 && (unsigned char)s[i + 1] >= 0x90);
    if (ok) o.append(s.substr(i, n)), i += n;
    else o += '?', ++i;
  }
  return o;
}

std::string trim(std::string s) {
  auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (!s.empty() && ws(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && ws(s[i])) ++i;
  return s.substr(i);
}

std::string format_duration(int64_t ms) {
  if (ms < 0) ms = 0;
  int64_t t = ms / 1000, h = t / 3600, m = (t / 60) % 60, s = t % 60;
  return h ? std::format("{}:{:02}:{:02}", h, m, s) : std::format("{}:{:02}", m, s);
}

std::string format_bytes(uint64_t b) {
  const char* u[] = {"B", "KB", "MB", "GB", "TB"};
  double v = static_cast<double>(b);
  int i = 0;
  while (v >= 1024 && i < 4) { v /= 1024; ++i; }
  return i == 0 ? std::format("{} B", b) : std::format("{:.1f} {}", v, u[i]);
}

std::string random_hex(size_t bytes) {
  std::random_device rd;  // not thread_local: MinGW can crash cleaning those up when a thread ends
  std::string out;
  out.reserve(bytes * 2);
  for (size_t i = 0; i < bytes; ++i) out += std::format("{:02x}", rd() & 0xff);
  return out;
}

#ifdef _WIN32
std::wstring widen(std::string_view s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
std::string narrow(std::wstring_view w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
#endif

}  // namespace gl
