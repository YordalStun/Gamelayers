#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>
#include "ffmpeg.h"

namespace gl {

// The file behind an MP4 that is being recorded. The MP4 grows in pieces that each stand on
// their own, so a crash costs a second at most. When the recording ends, an index of the whole
// file goes to the end and a few bytes at the front turn it into an ordinary MP4. Those few
// bytes are held back until the index is safely on the drive: with a full drive or a power cut
// it stays a file in pieces, which can still be repaired.
class RecordingFile {
 public:
  ~RecordingFile() { close(); }
  bool open(const std::filesystem::path& p, std::string* err);
  AVIOContext* io() const { return io_; }
  void hold_front();     // from here on, changes to what's already written wait
  bool finish(bool ok);  // true: they're in, and the file is closed. ok = false: back to the pieces
  void close();

 private:
  static int write_cb(void* self, const uint8_t* d, int n);
  static int64_t seek_cb(void* self, int64_t to, int whence);
  bool put(int64_t at, const uint8_t* d, size_t n);

  HANDLE h_ = INVALID_HANDLE_VALUE;
  AVIOContext* io_ = nullptr;
  int64_t pos_ = 0, size_ = 0;
  int64_t held_ = -1;  // size when hold_front was called
  bool failed_ = false;
  std::vector<std::pair<int64_t, std::vector<uint8_t>>> front_;
};

}  // namespace gl
