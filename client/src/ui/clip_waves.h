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

// How loud each sound of a recording is, for the row of bars under a crew clip. Read in the background,
// twenty seconds at a time.
class SoundWaves {
 public:
  static constexpr int kStep = 100;                                  // ms for one value
  using Tracks = std::vector<std::vector<float>>;                    // each sound: 0..1 every kStep
  ~SoundWaves() { let_go(); }
  void tell(HWND hwnd, UINT msg) { hwnd_ = hwnd; msg_ = msg; }       // posted when there's more
  // Between two moments, how loud each track is at its loudest. Empty: on its way, or it can't be read.
  std::vector<float> at(const std::filesystem::path& file, int64_t from_ms, int64_t to_ms);
  void let_go();

 private:
  static constexpr int64_t kBlock = 20'000;
  using Key = std::pair<std::wstring, int64_t>;
  void run();

  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  std::mutex mu_;
  std::condition_variable more_;
  std::vector<Key> wanted_;
  std::map<Key, std::shared_ptr<const Tracks>> have_;
  std::atomic<bool> stop_{false};
  std::thread worker_;
};

}  // namespace gl::ui
