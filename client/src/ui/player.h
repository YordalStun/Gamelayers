#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>

struct IMFPMediaPlayer;

namespace gl::ui {

// Plays a recording inside the Library (Windows Media Foundation, so it uses
// the GPU's video decoder). Plays the first audio track, the full mix.
class VideoPlayer {
 public:
  ~VideoPlayer() { close(); }
  bool open(HWND parent, const std::filesystem::path& file);  // paused at 0
  void close();
  bool is_open() const { return player_ != nullptr; }
  const std::filesystem::path& file() const { return file_; }
  void place(RECT r);          // in parent client pixels; hides if empty
  void play();
  void pause();
  void toggle();
  bool playing() const;
  void seek(int64_t ms);       // also works before the file has finished opening
  int64_t position_ms() const;
  int64_t duration_ms() const;
  void tick();                 // apply a pending seek once the file is ready
  void repaint();

 private:
  IMFPMediaPlayer* player_ = nullptr;
  HWND video_ = nullptr;
  std::filesystem::path file_;
  int64_t pending_seek_ = -1;
  bool want_play_ = false;
  bool was_playing_ = false;
};

}  // namespace gl::ui
