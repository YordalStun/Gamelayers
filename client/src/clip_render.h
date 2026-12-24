#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "gl/clip_edit.h"
#include "gl/util.h"

namespace gl {

// One part of a clip: whose file, which piece of it, how it's framed and how loud each sound is.
struct RenderPiece {
  fs::path file;
  int64_t from_ms = 0, to_ms = 0;                   // in the file's own time
  float pan = 0.5f;
  bool whole = false;
  std::vector<PictureSpan> picture;                 // empty: the whole frame, always
  struct Sound { int track = 0; ClipSound kind = ClipSound::All; float gain = 1; bool mono = false; };
  std::vector<Sound> sounds;
};

struct RenderJob {
  std::vector<RenderPiece> pieces;
  ClipOutput out;
  ClipFormat format = ClipFormat::Mp4;
  int64_t limit_bytes = 0;                          // it has to fit in this; 0 = any size
  fs::path dst;                                     // written next to it first, so a half clip never stands there
};

struct RenderResult {
  std::string encoder;
  int64_t bytes = 0;
  int frames = 0;
  int tries = 1;
};

// Makes the clip: every part cut exactly, in one size, one after the other, with its own sound.
bool render_clip(const RenderJob& job, const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                 std::string* err, RenderResult* result = nullptr);

}  // namespace gl
