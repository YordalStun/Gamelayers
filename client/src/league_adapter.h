#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "gl/league.h"
#include "gl/session.h"

namespace gl {

// Polls League's Live Client Data API (local only) once a second while
// recording and turns your kills, deaths, objectives and so on into markers.
class LeagueAdapter {
 public:
  using ElapsedFn = std::function<int64_t()>;
  using MarkerFn = std::function<void(const Marker&)>;
  using StatsFn = std::function<void(const nlohmann::json&)>;  // match_stats + "result"
  ~LeagueAdapter() { stop(); }
  void start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats = {});
  void stop();
  bool connected() const { return connected_; }
  std::string player() const;
  // Same for everyone in the match: a hash of the sorted player names and mode.
  std::string match_key() const;

 private:
  void run();
  std::thread th_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> connected_{false};
  ElapsedFn elapsed_;
  MarkerFn on_marker_;
  StatsFn on_stats_;
  mutable std::mutex mu_;
  std::string player_;
  std::string match_key_;
};

}  // namespace gl
