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
}  // namespace gl
