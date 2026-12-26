#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include "update_fetch.h"

namespace gl {

constexpr UINT WM_UPDATE = WM_APP + 60;  // its state changed

// Keeps Lobby Tapes up to date from its releases on GitHub: looks a moment after the app opens and
// every few hours, and downloads a newer build in the background. Never while you play. Installing it
// is up to the app: when you ask for it, when it starts, or when nobody is using it.
class Updater {
 public:
  struct State {
    enum What { Unknown, Looking, Newest, Getting, Ready, Failed } what = Unknown;
    int build = 0;           // the newer one, when Getting or Ready
    int percent = 0;         // when Getting
    std::string why;         // when Failed
    int64_t looked_ms = 0;   // last time GitHub answered
    std::string text() const;  // for the About page
  };
  void start(HWND notify, bool by_itself);
  void stop();
  void set_by_itself(bool on);
  void set_in_game(bool g) { in_game_ = g; }
  void look_now();  // the button
  State state() const;
  std::optional<UpdateInfo> ready() const;
  void lost();  // what was downloaded isn't complete any more: gets it again

 private:
  void run();
  void look();
  void set(const std::function<void(State&)>& change);

  HWND notify_ = nullptr;
  std::thread worker_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  State state_;
  std::optional<UpdateInfo> ready_;
  bool asked_ = false;
  std::atomic<bool> by_itself_{true}, in_game_{false}, stop_{false};
};

}  // namespace gl
