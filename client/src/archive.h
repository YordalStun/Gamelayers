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

// Looks after disk space in the background:
//  - over the storage cap: removes the oldest recordings you haven't kept
//    (never one under a day old, never one in progress);
//  - overnight, in the chosen window and only while you're away and no game
//    is open: re-encodes recordings older than "keep full quality for" with
//    NVENC (AV1 / HEVC / H.264), checks the result, then replaces the original.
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
  void enforce_cap(const Config& c);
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
};

// Re-encode one video (audio copied) into dst. `cancel` is checked between
// packets; progress gets 0..1. Uses the GPU decoder when it can.
bool compress_video(const fs::path& src, const fs::path& dst, const std::string& codec, int cq,
                    const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                    std::string* err);

}  // namespace gl
