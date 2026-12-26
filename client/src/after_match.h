#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include "matches.h"

namespace gl {
class PackStore;

// Moments that only come after the match, from a website that knows it by then: Deadlock, from deadlock-api.com. Only with
// that game's pack on this PC, which is the player's choice to have it asked. What it's told is the number of your Steam
// account and of your matches. Never during a game, and never more often than needed: the longer ago, the less often.
class AfterMatch {
 public:
  ~AfterMatch() { stop(); }
  void start(HWND notify, UINT msg, PackStore* packs, MatchFolders folders);  // msg: lParam: std::wstring* (owned by receiver), what was found
  void stop();
  void wake();
  void set_folders(MatchFolders folders);
  void set_in_game(bool on) { in_game_ = on; }
  void set_highlights(int before_s, int after_s) { before_s_ = before_s, after_s_ = after_s; }

  // Which Steam account is signed in on this PC now, 0: none.
  static int64_t steam_account();

 private:
  void run();
  void look();
  bool held() const { return stop_ || in_game_; }
  enum class Did { Later, Wrote, Over };
  Did deadlock(const fs::path& dir, const struct Session& s, double server_s, int64_t account, std::wstring* said);
  std::string hero(int64_t id);

  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  PackStore* packs_ = nullptr;
  MatchFolders folders_;
  std::thread th_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::atomic<bool> stop_{false}, in_game_{false};
  std::atomic<int> before_s_{30}, after_s_{10};
  bool woken_ = false;
  std::map<std::string, int64_t> next_;      // recording -> when to ask again (steady ms)
  std::map<int64_t, double> clocks_;         // match -> what its replay said
  std::map<int64_t, std::string> heroes_;
};

}  // namespace gl
