#pragma once
#include <memory>
#include <string>
#include "ffmpeg.h"
#include "gl/util.h"

namespace gl {

struct FrameDel { void operator()(AVFrame* f) const { av_frame_free(&f); } };
using Frame = std::unique_ptr<AVFrame, FrameDel>;
Frame new_picture(int w, int h, AVPixelFormat fmt = AV_PIX_FMT_YUV420P);

// The pictures of a recording, one after the other, from any moment on.
class Pictures {
 public:
  virtual ~Pictures() = default;
  virtual bool seek(int64_t ms) = 0;                 // to a whole picture at or before this
  virtual Frame next(int64_t* ms) = 0;               // null at the end
};
// Null if it can't be read. `whole_only`: just the pictures that stand on their own (every second or two), which is quick.
std::unique_ptr<Pictures> open_pictures(const fs::path& file, std::string* why, bool whole_only = false);

}  // namespace gl
