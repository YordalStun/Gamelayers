#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "gl/config.h"

namespace gl {

constexpr UINT WM_ARCHIVE_NOTE = WM_APP + 30;  // lParam: std::wstring* (owned by receiver)
constexpr UINT WM_ARCHIVE_MOVED = WM_APP + 31;  // a match is in the archive folder now

// Looks after disk space in the background:
//  - over the storage cap: removes the oldest recordings you haven't kept
//    (never one under a day old, never one in progress). With an archive folder they
//    move there instead, and only go when that is full too;
//  - overnight, in the chosen window and only while you're away and no game
//    is open: re-encodes recordings older than "keep full quality for", on the
//    graphics card when it can and else on the processor (AV1 and H.266), checks
//    that the result is whole and plays here, then replaces the original and moves
//    it to the archive folder, if there is one.
// Stops at once when you come back or a game starts, and tries again later.
class ArchiveWorker {
 public:
  ~ArchiveWorker() { stop(); }
  void start(HWND notify, const Config& cfg);
  void stop();
  void set_config(const Config& cfg);
  void set_in_game(bool g) { in_game_ = g; if (g) abort_ = true; }
  void wake();
  std::string status() const;

 private:
  void run();
  void keep_to_limits(const Config& c);
  bool move_one(const Config& c);
  void tell_moved();
  bool compress_one(const Config& c);
  void note(const std::wstring& s);
  void set_status(std::string s);

  HWND notify_ = nullptr;
  Config cfg_;
  std::thread th_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  bool stop_ = false, woken_ = false;
  std::atomic<bool> in_game_{false};
  std::atomic<bool> abort_{false};
  std::string status_;
  std::string unplayable_;  // a format Windows couldn't show here: don't spend another night on it
};

struct CompressStats {
  double max_s = 0;           // in: stop early after this many seconds and finish the file (0 = the whole video)
  std::string encoder;        // out
  bool hw_encoder = false;
  double video_s = 0;         // how much video was done, and how long that took
  double took_s = 0;
};

// Re-encode one video (audio copied) into dst. `cancel` is checked between
// packets; progress gets 0..1. Uses the graphics card when it can.
bool compress_video(const fs::path& src, const fs::path& dst, const std::string& codec, int cq,
                    const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                    std::string* err, CompressStats* stats = nullptr);

// Whether Windows can show this video, which is what the app's player uses.
// Reads a few frames; false when a codec is missing.
bool windows_can_play(const fs::path& file);

}  // namespace gl
