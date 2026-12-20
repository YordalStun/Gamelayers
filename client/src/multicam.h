#pragma once
#include <atomic>
#include <functional>
#include <string>
#include "gl/util.h"

namespace gl {
// Makes the small copy friends see in multi-cam: 720p, 30 fps, H.264, with the
// full-mix audio track. Runs after the game, never during one: `cancel` stops it.
bool make_multicam_copy(const fs::path& src, const fs::path& dst, const std::atomic<bool>& cancel,
                        const std::function<void(double)>& progress, std::string* err);
}
