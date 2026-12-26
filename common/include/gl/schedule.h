#pragma once
#include <optional>
#include <string_view>

namespace gl {
std::optional<int> parse_hhmm(std::string_view s);         // "01:30" -> 90
bool in_window(int now_min, int start_min, int end_min);   // handles windows past midnight
struct ArchiveGate {
  int cpu_limit = 25, gpu_limit = 25;
  int window_start = 60, window_end = 420;
};
// Both rules must hold, and never while a game runs.
bool archive_may_run(const ArchiveGate& g, double cpu_pct, double gpu_pct, int now_min, bool game_running);
}
