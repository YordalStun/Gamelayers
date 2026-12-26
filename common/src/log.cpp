#include "gl/log.h"
#include <cstdio>
#include <fstream>
#include <mutex>

namespace gl {
namespace {
struct State {
  std::mutex mu;
  std::ofstream out;
  fs::path dir;
  std::string base;
  uint64_t max_bytes = 5ull << 20;
  int keep = 5;
  uint64_t written = 0;
  LogLevel level = LogLevel::Info;
};
State& st() { static State s; return s; }

fs::path file_n(const State& s, int n) {
  return s.dir / (n == 0 ? s.base + ".log" : s.base + "." + std::to_string(n) + ".log");
}

void rotate(State& s) {
  s.out.close();
  std::error_code ec;
  fs::remove(file_n(s, s.keep - 1), ec);
  for (int i = s.keep - 2; i >= 0; --i) fs::rename(file_n(s, i), file_n(s, i + 1), ec);
  s.out.open(file_n(s, 0), std::ios::app | std::ios::binary);
  s.written = 0;
}
const char* name(LogLevel l) {
  switch (l) { case LogLevel::Debug: return "DEBUG"; case LogLevel::Info: return "INFO "; case LogLevel::Warn: return "WARN "; default: return "ERROR"; }
}
}  // namespace

void Log::init(const fs::path& dir, const std::string& base, uint64_t max_bytes, int keep) {
  auto& s = st();
  std::lock_guard lk(s.mu);
  std::error_code ec;
  fs::create_directories(dir, ec);
  s.dir = dir; s.base = base; s.max_bytes = max_bytes; s.keep = keep < 1 ? 1 : keep;
  if (s.out.is_open()) s.out.close();  // opening an open one would break it
  s.out.clear();
  s.out.open(file_n(s, 0), std::ios::app | std::ios::binary);
  s.written = fs::exists(file_n(s, 0), ec) ? fs::file_size(file_n(s, 0), ec) : 0;
}

void Log::set_level(LogLevel l) { std::lock_guard lk(st().mu); st().level = l; }

void Log::write(LogLevel l, std::string_view msg) {
  auto& s = st();
  std::lock_guard lk(s.mu);
  if (l < s.level) return;
  int64_t now = unix_ms();
  std::string line = utc_iso(now);
  line.insert(line.size() - 1, std::format(".{:03}", now % 1000));
  line += std::format(" {} {}\n", name(l), msg);
  if (s.out.is_open()) {
    if (s.written + line.size() > s.max_bytes) rotate(s);
    s.out << line;
    s.out.flush();
    s.written += line.size();
  }
  if (!s.out.is_open() || l >= LogLevel::Warn) std::fputs(line.c_str(), stderr);
}

fs::path Log::current_file() { std::lock_guard lk(st().mu); return st().dir.empty() ? fs::path{} : file_n(st(), 0); }
void Log::shutdown() { std::lock_guard lk(st().mu); st().out.close(); }

}  // namespace gl
