#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include "gl/util.h"

namespace gl {

constexpr UINT WM_SYNC_SIGNIN = WM_APP + 20;  // the worker needs the user to sign in
constexpr UINT WM_SYNC_STATUS = WM_APP + 21;  // status text changed

// Background work for the Crew Clips server: presence every 30 s and, whenever
// the player isn't in a game, the 720p multi-cam copy of each finished session
// and its resumable upload.
class SyncWorker {
 public:
  ~SyncWorker() { stop(); }
  void start(HWND notify, fs::path recordings);
  void stop();
  void wake();
  // state: idle | queue | in_game
  void set_presence(const std::string& state, const std::string& game_id, const std::string& match_key);
  void set_root(fs::path recordings);  // the recordings folder moved
  void signed_in();  // after the UI signed in: start working again
  std::string status() const;

 private:
  void run();
  void set_status(std::string s);

  HWND notify_ = nullptr;
  fs::path root_;
  std::thread th_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  bool stop_ = false, woken_ = false;
  std::string state_ = "idle", game_id_, match_key_;
  std::atomic<bool> in_game_{false};
  std::atomic<bool> asked_signin_{false};
  std::string status_;
};

}  // namespace gl
