#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include "game_adapter.h"
#include "gl/cs2.h"

namespace gl {

// Counter-Strike 2 through Game State Integration: CS2 POSTs its game state to
// a small HTTP listener on 127.0.0.1 while you play; the cs2::Tracker turns it
// into markers. Needs our cfg file in CS2's cfg folder (install_cs2_config).
class Cs2Adapter : public GameAdapter {
 public:
  ~Cs2Adapter() override { stop(); }
  void start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) override;
  void stop() override;
  bool connected() const override;
  std::wstring short_name() const override { return L"CS2"; }
  bool records_per_match() const override { return true; }
  bool in_match() const override { return connected() && on_map_; }
  bool match_over() const override;
  std::string match_key() const override;
  std::string presence_key() const override;

 private:
  void run();
  void handle(const std::string& body, int64_t received_ms);
  std::thread th_;
  std::atomic<bool> stop_{false};
  std::atomic<int64_t> last_state_ms_{0};
  std::atomic<bool> on_map_{false};
  std::atomic<bool> was_on_map_{false};
  std::atomic<int64_t> left_map_ms_{0};
  std::string token_;
  ElapsedFn elapsed_;
  MarkerFn on_marker_;
  StatsFn on_stats_;
  cs2::Tracker tracker_;
  mutable std::mutex mu_;
  std::string match_key_, presence_key_;
};

struct Cs2Install {
  bool found = false;        // CS2 is installed in a Steam library we could read
  bool written = false;      // the cfg file is new or changed: CS2 picks it up on its next start
  std::wstring cfg_file;
  std::string token;
  std::string error;
};
// Finds CS2 through Steam's library list and writes our Game State Integration
// cfg there (keeping the token of an earlier one).
Cs2Install install_cs2_config();
// The token in the installed cfg (installs it first if needed).
std::string cs2_token();

}  // namespace gl
