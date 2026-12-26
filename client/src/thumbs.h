#pragma once
#include <string>
#include <vector>
#include "gl/highlights.h"
#include "gl/session.h"

namespace gl {

// Grab frames from the session's finished video and save
//   thumb.jpg          640x360, the tile picture
//   frames/NN.jpg      320x180, the strip shown on the match page
// Records them in s.extra["thumbs"]. Never throws; false if nothing was made.
bool make_thumbnails(const fs::path& dir, Session& s);
// 24-bit BGR pixels to a JPEG file (written to .part, then renamed).
bool save_jpeg_bgr(const fs::path& file, const uint8_t* bgr, int w, int h, int stride);

}  // namespace gl
