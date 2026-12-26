#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "d3d.h"
#include "gl/util.h"

struct AVFrame;

namespace gl {

// A short video the app itself shows (the forest behind the first setup, later the themes).
// Decoded ahead on a thread of its own, on the graphics card when it can.
class FilmClip {
 public:
  using Frame = std::shared_ptr<AVFrame>;
  // Starts decoding at once, so it can be opened before it's needed. A loop goes on for ever.
  // Without a card, `threads` of the processor do it (0: as many as it likes).
  FilmClip(const GpuDevice* gpu, fs::path file, bool loop, int threads = 0);
  ~FilmClip();
  FilmClip(const FilmClip&) = delete;
  FilmClip& operator=(const FilmClip&) = delete;

  int64_t frames() const { return frames_; }  // 0 until it's open
  double fps() const { return fps_; }
  double seconds() const { return fps_ > 0 ? (double)frames_ / fps_ : 0; }
  bool failed() const { return failed_; }
  bool ready() const;                          // its first picture is there
  // The newest picture that is due at `index` (counting on when it repeats), and which one that is.
  // Older ones are let go. Null until the first one is decoded.
  Frame at(int64_t index, int64_t* which = nullptr);

 private:
  void run(const GpuDevice* gpu);
  bool put(Frame f, int64_t index);            // waits for room; false when it has to stop

  fs::path file_;
  bool loop_;
  int threads_;
  std::atomic<int64_t> frames_{0};
  std::atomic<double> fps_{30};
  std::atomic<bool> failed_{false}, stop_{false};
  mutable std::mutex mu_;
  std::condition_variable room_;
  struct Item { Frame f; int64_t index; };
  std::deque<Item> next_;
  Item now_{nullptr, -1};
  std::thread th_;
};

// A sound from a file (AAC or WAV), whole, as 48 kHz stereo.
bool decode_sound(const fs::path& file, std::vector<float>* pcm);

}  // namespace gl
