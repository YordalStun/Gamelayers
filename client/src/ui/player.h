#pragma once
#include <windows.h>
#include <d2d1.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct IMFPMediaPlayer;
struct IMFMediaSource;

namespace gl::ui {

// The audio streams of a media source, as stream indices, in the order the
// tracks are stored in the file (Full mix, Mic, ...). Windows numbers streams
// its own way, so a track must be found by its track ID, not its position.
std::vector<unsigned long> audio_stream_order(IMFMediaSource* src);
// The same, but checked by listening: each track as Windows decodes it is compared
// with the file's own tracks (decoded by FFmpeg) so the right sound gets the right
// name whatever order Windows lists them in. Remembered per file; slow the first time.
std::vector<unsigned long> audio_streams_by_sound(const std::filesystem::path& file);
IMFMediaSource* open_media_source(const std::wstring& file);  // nullptr if Windows can't open it
bool media_foundation_ready();
// Self-test: what Windows plays for audio track k (counted the player's way):
// loudness and pitch of the first second. `order` gets Windows' stream numbers.
bool windows_hears(const std::filesystem::path& file, int k, double* rms, double* hz, std::string* order);

// Plays a recording inside the Library (Windows Media Foundation, so it uses
// the GPU's video decoder). Plays the first audio track, the full mix.
class VideoPlayer {
 public:
  ~VideoPlayer() { close(); }
  // Paused at 0. `audio` picks which audio track plays (0 = the first, the full mix);
  // the others are switched off so Windows can't choose a different one.
  bool open(HWND parent, const std::filesystem::path& file, int audio = 0);
  int audio_track() const { return audio_; }
  void close();
  bool is_open() const { return player_ != nullptr; }
  const std::filesystem::path& file() const { return file_; }
  void place(RECT r);          // in parent client pixels; hides if empty
  void play();
  void pause();
  void toggle();
  bool playing() const;
  bool wants_play() const { return want_play_; }  // playing, or about to (it takes a moment to start)
  void seek(int64_t ms);       // also works before the file has finished opening
  void show(int64_t ms);       // paused: go there and show that picture (for dragging along the timeline)
  bool showing() const { return want_show_; }  // that picture isn't on the screen yet
  bool seeking() const;        // on its way to where it was sent; position_ms() already says where that is
  int64_t position_ms() const;
  int64_t duration_ms() const;
  void tick();                 // apply a pending seek once the file is ready
  void repaint();
  void piece(D2D1_RECT_F part);  // show only this part of the picture, 0..1 each way
  // Several videos side by side (multicam): one is heard, the others follow it.
  void mute(bool on);
  bool rate(float r);          // 1 = normal speed; false if Windows can't for this file
  float rate() const { return rate_; }
  void swap(VideoPlayer& o);   // they trade videos, both play on; the click stays where it is
  std::function<void()> on_click;  // instead of play / pause
  std::function<bool()> no_cursor; // hide the mouse on it (full screen, nobody touching anything)

  int64_t true_position_ms() const;
  HWND window() const { return video_; }  // for the tests

 private:
  IMFPMediaPlayer* player_ = nullptr;
  HWND video_ = nullptr;
  RECT placed_{};              // where that is now; empty: hidden
  std::filesystem::path file_;
  int64_t pending_seek_ = -1;
  int64_t sent_to_ = -1;       // the last seek, until the player got there
  unsigned long long sent_at_ = 0;
  bool want_play_ = false;
  bool want_show_ = false;     // paused: draw the picture as soon as the player is there
  struct Events;
  Events* events_ = nullptr;   // what the player says it has done
  int asked_ = 0;              // how many times it was sent somewhere
  bool was_playing_ = false;
  bool muted_ = false;
  float rate_ = 1;
  D2D1_RECT_F piece_{0, 0, 1, 1};
  int audio_ = 0;
};

}  // namespace gl::ui
