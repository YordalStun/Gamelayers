#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "gl/util.h"

namespace gl {

// Every sound track of a recording, side by side, from any moment on: 48 kHz stereo.
// The clip editor plays from it and a saved clip is mixed from it, so they sound the same.
class TrackReader {
 public:
  TrackReader();
  ~TrackReader();
  bool open(const fs::path& file, std::string* err = nullptr);
  int tracks() const;
  std::string title(int track) const;
  void only(const std::vector<int>& tracks);   // the others are never decoded and stay silent
  void seek(int64_t ms);                       // the next read starts here, exactly
  // The next `frames` of every track (left, right, left, ...), silence where there's nothing.
  void read(size_t frames, std::vector<std::vector<float>>& out);
  int64_t at() const;                          // in frames from the file's start
  bool ended() const;                          // nothing but silence from here on

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
};

// Plays a recording's tracks together, each as loud as you like, in step with a (silent) video.
class SoundPlayer {
 public:
  ~SoundPlayer() { close(); }
  bool open(const fs::path& file);             // returns at once; silent until it's ready
  void close();
  bool is_open() const { return speaker_.joinable(); }
  const fs::path& file() const { return file_; }
  // For each track; changes are smoothed. `mono`: tracks with sound on one side only are heard on both.
  void volumes(const std::vector<float>& v, const std::vector<bool>& mono = {});
  std::vector<float> levels() const;           // how loud each track is right now, 0..1, with its volume
  void follow(int64_t video_ms, bool playing); // where the video is now; call this often
  // For tests: what would go to the speakers next, without any. `ahead_ms`: how much is waiting in them.
  void render(float* out, size_t frames, double ahead_ms = 0);
  bool open_silently(const fs::path& file);    // reads, but opens no speakers
  bool waiting() const;                        // it has nothing for this moment yet

 private:
  struct Block { int64_t at = 0; size_t frames = 0; std::vector<std::vector<float>> t; };
  void read_ahead();
  void speak();
  bool stream();
  double want(double ahead_ms) const;          // the frame that belongs to the picture now; mu_ held
  void trim();

  fs::path file_;
  mutable std::mutex mu_;
  std::condition_variable room_;
  std::deque<Block> ring_;                     // one after the other, without holes
  std::vector<float> vol_, now_;               // asked for, and where it is on the way there
  std::vector<bool> mono_;
  std::vector<float> peak_;                    // for the meters: up at once, down slowly
  double at_ = 0;                              // the next frame to play
  double rate_ = 1;                            // a touch faster or slower to stay with the picture
  float master_ = 0;                           // softly on and off
  int64_t anchor_ms_ = 0, anchor_t_ = 0;       // the video was here then
  bool playing_ = false, placed_ = false;
  int64_t seek_ = -1;                          // frame to read on from
  bool reading_done_ = false;
  std::atomic<bool> stop_{false};
  std::thread reader_, speaker_;
  HANDLE wake_ = nullptr;
};

}  // namespace gl
