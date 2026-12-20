#pragma once
#include <vector>
#include "gl/session.h"

namespace gl {
// Cuts a window around every "high" marker (default 30 s before, 10 s after),
// merges windows that overlap or touch, and clamps them to the recording.
std::vector<Highlight> build_highlights(const std::vector<Marker>& markers, int64_t duration_ms,
                                        int64_t pre_ms, int64_t post_ms);

struct ThumbShot {
  int64_t time_ms = 0;   // in the session
  std::string label;     // marker label, or empty
};
// Which moments the Library shows as pictures: your big plays first (high
// markers, a moment after they happen), topped up with evenly spread frames,
// at most `max`, in time order. Never 0 or the very end of the video.
std::vector<ThumbShot> pick_thumb_times(const std::vector<Marker>& markers, int64_t duration_ms, int max = 8);
}
