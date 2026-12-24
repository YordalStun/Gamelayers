#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <vector>
#include "gl/clip_edit.h"
#include "gl/util.h"

namespace gl {
// A recording is in more than one file if the game changed its size part-way.
struct CopyPart {
  fs::path file;
  int64_t start_ms = 0;  // on the recording's clock
};
// Makes the small copy friends see in multi-cam: 720p, 30 fps, H.264, one file for the whole recording,
// with the full mix first and then the sounds a clip has sliders for. If the parts have different shapes,
// each keeps its own, with bars, and the file says where the picture is (spans_from_text).
// Runs after the game, never during one: `cancel` stops it.
bool make_multicam_copy(const std::vector<CopyPart>& parts, const std::vector<SharedTrack>& tracks, const fs::path& dst, const std::atomic<bool>& cancel,
                        const std::function<void(double)>& progress, std::string* err);
}
