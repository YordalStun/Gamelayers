#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace gl::ui {

// Small pictures out of recordings, for the clip editor's strip. Made in the background, the ones
// asked for last first. A picture can be a second or two early: only whole ones are read, which is quick.
class ClipFrames {
 public:
  struct Pic {
    unsigned long long id = 0;
    int w = 0, h = 0;
    std::vector<unsigned char> bgra;
  };
  ~ClipFrames() { let_go(); }
  void tell(HWND hwnd, UINT msg) { hwnd_ = hwnd; msg_ = msg; }     // posted when there's a new one
  std::shared_ptr<const Pic> at(const std::filesystem::path& file, int64_t ms);  // null: on its way, or it can't be read
  void let_go();               // of every file, at once: one is about to be moved or deleted

 private:
  struct Key {
    std::wstring file;
    int64_t slot = 0;          // in seconds
    bool operator==(const Key&) const = default;
    auto operator<=>(const Key&) const = default;
  };
  void run();

  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  std::mutex mu_;
  std::condition_variable more_;
  std::vector<Key> wanted_;    // the last one is next
  std::map<Key, std::shared_ptr<const Pic>> have_;  // null: it can't be made
  std::atomic<bool> stop_{false};
  std::thread worker_;
};

}  // namespace gl::ui
