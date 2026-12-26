#include "gl/schedule.h"
#include <cstdio>
#include <string>

namespace gl {
std::optional<int> parse_hhmm(std::string_view s) {
  int h = 0, m = 0;
  std::string str(s);
  if (std::sscanf(str.c_str(), "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return std::nullopt;
  return h * 60 + m;
}
bool in_window(int now, int start, int end) {
  if (start == end) return true;  // whole day
  if (start < end) return now >= start && now < end;
  return now >= start || now < end;  // e.g. 22:00-06:00
}
bool archive_may_run(const ArchiveGate& g, double cpu, double gpu, int now_min, bool game_running) {
  if (game_running) return false;
  return cpu < g.cpu_limit && gpu < g.gpu_limit && in_window(now_min, g.window_start, g.window_end);
}
}  // namespace gl
