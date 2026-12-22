#include "gl/highlights.h"
#include <algorithm>

namespace gl {
std::vector<Highlight> build_highlights(const std::vector<Marker>& markers, int64_t duration_ms,
                                        int64_t pre_ms, int64_t post_ms) {
  std::vector<const Marker*> high;
  for (auto& m : markers) if (m.weight == "high") high.push_back(&m);
  std::sort(high.begin(), high.end(), [](auto* a, auto* b) { return a->time_ms < b->time_ms; });
  std::vector<Highlight> out;
  for (auto* m : high) {
    int64_t s = std::max<int64_t>(0, m->time_ms - pre_ms);
    int64_t e = m->time_ms + post_ms;
    if (duration_ms > 0) e = std::min(e, duration_ms);
    if (e <= s) continue;
    if (!out.empty() && s <= out.back().end_ms) {
      auto& h = out.back();
      h.end_ms = std::max(h.end_ms, e);
      h.marker_ids.push_back(m->id);
      if (h.label.find(m->label) == std::string::npos) h.label += " + " + m->label;
    } else {
      Highlight h;
      h.start_ms = s; h.end_ms = e; h.marker_ids = {m->id}; h.label = m->label;
      out.push_back(std::move(h));
    }
  }
  return out;
}

std::vector<ThumbShot> pick_thumb_times(const std::vector<Marker>& markers, int64_t duration_ms, int max) {
  std::vector<ThumbShot> out;
  if (duration_ms <= 2000 || max <= 0) return out;
  const int64_t lo = std::min<int64_t>(5000, duration_ms / 10), hi = duration_ms - 1000;
  auto near_taken = [&](int64_t t) {
    for (auto& o : out) if (std::llabs(o.time_ms - t) < duration_ms / (max * 3)) return true;
    return false;
  };
  for (const auto& m : markers) {
    if ((int)out.size() >= max / 2 + 1) break;
    if (m.weight != "high") continue;
    int64_t t = std::clamp<int64_t>(m.time_ms + 1500, lo, hi);  // just after: the kill on screen
    if (!near_taken(t)) out.push_back({t, m.label});
  }
  for (int i = 0; (int)out.size() < max && i < max * 2; ++i) {
    int64_t t = lo + (hi - lo) * (2 * i + 1) / (max * 4);  // spread, then fill gaps
    if (i >= max) t = lo + (hi - lo) * (2 * (i - max)) / (max * 2);
    t = std::clamp(t, lo, hi);
    if (!near_taken(t)) out.push_back({t, ""});
  }
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.time_ms < b.time_ms; });
  return out;
}
}  // namespace gl
