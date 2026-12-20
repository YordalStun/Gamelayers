#pragma once
#include <vector>
#include "gl/session.h"

namespace gl {
// Cuts a window around every "high" marker (default 30 s before, 10 s after),
// merges windows that overlap or touch, and clamps them to the recording.
std::vector<Highlight> build_highlights(const std::vector<Marker>& markers, int64_t duration_ms,
                                        int64_t pre_ms, int64_t post_ms);
}
