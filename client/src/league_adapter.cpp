#include "league_adapter.h"
#include <windows.h>
#include <cmath>
#include <optional>
#include <algorithm>
#include <format>
#include <set>
#include <vector>
#include "gl/log.h"
#include "http.h"
#include "guard.h"

namespace gl {
namespace {
HttpResult api(const char* path) {
  HttpRequest r;
  r.host = L"127.0.0.1";
  r.port = league::kPort;
  r.path = std::string("/liveclientdata/") + path;
  r.ignore_cert_errors = true;  // Riot's local API uses its own self-signed cert
  r.timeout_ms = 1500;
  return http(r);
}
std::optional<nlohmann::json> get_json(const char* path) {
  auto r = api(path);
  if (r.status != 200) return std::nullopt;
  auto j = nlohmann::json::parse(r.body, nullptr, false);
  if (j.is_discarded()) return std::nullopt;
  return j;
}
}  // namespace

void LeagueAdapter::start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) {
  stop();
  elapsed_ = std::move(elapsed);
  on_marker_ = std::move(on_marker);
  on_stats_ = std::move(on_stats);
  stop_ = false;
  th_ = std::thread([this] { guarded("League events", [this] { run(); }); });
}

void LeagueAdapter::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
  connected_ = false;
}

std::string LeagueAdapter::match_key() const {
  std::lock_guard lk(mu_);
  return match_key_;
}

static std::string compute_match_key(const nlohmann::json& players, const nlohmann::json& stats) {
  std::vector<std::string> names;
  if (players.is_array())
    for (const auto& p : players) {
      if (!p.is_object()) continue;
      std::string n = p.value("riotId", p.value("summonerName", ""));
      if (!n.empty()) names.push_back(to_lower(n));
    }
  if (names.size() < 2) return {};
  std::sort(names.begin(), names.end());
  std::string all = stats.is_object() ? stats.value("gameMode", "") + "|" + std::to_string(stats.value("mapNumber", 0)) : "";
  for (auto& n : names) all += "|" + n;
  uint64_t h = 1469598103934665603ull;  // FNV-1a: stable across builds and PCs
  for (unsigned char c : all) { h ^= c; h *= 1099511628211ull; }
  return std::format("lol-{:016x}", h);
}

std::string LeagueAdapter::player() const {
  std::lock_guard lk(mu_);
  return player_;
}

void LeagueAdapter::run() {
  league::Clock clock;
  std::set<int> seen;
  int64_t last_sync = 0;
  bool first_batch = true;
  int64_t last_stats = 0;
  nlohmann::json stats = nlohmann::json::object();
  while (!stop_) {
    for (int i = 0; i < 10 && !stop_; ++i) Sleep(100);
    if (stop_) break;

    std::string me = player();
    if (me.empty()) {
      auto j = get_json("activeplayername");
      if (!j) { connected_ = false; continue; }  // loading screen: API not up yet
      me = league::parse_active_player(*j);
      std::lock_guard lk(mu_);
      player_ = me;
      log_info("league: connected, player {}", me);
    }
    if (match_key().empty()) {
      auto pl = get_json("playerlist");
      auto gs = get_json("gamestats");
      if (pl && gs) {
        std::string k = compute_match_key(*pl, *gs);
        std::lock_guard lk(mu_);
        match_key_ = k;
      }
    }
    // Re-sync the game clock to the recording every 30 s (the game can pause).
    if (!clock.synced || steady_ms() - last_sync > 30'000) {
      const int64_t before = elapsed_();
      auto j = get_json("gamestats");
      const int64_t after = elapsed_();
      if (auto gt = j ? league::parse_game_time(*j) : std::nullopt) {
        clock.sync(*gt, (before + after) / 2);
        last_sync = steady_ms();
      }
    }
    if (!clock.synced) continue;
    auto j = get_json("eventdata");
    if (!j) { connected_ = false; continue; }
    connected_ = true;
    // Your champion, K/D/A and CS for the Library, every 10 s (the last
    // reading before the game closes is what's kept).
    if (on_stats_ && steady_ms() - last_stats > 10'000) {
      last_stats = steady_ms();
      auto pl = get_json("playerlist");
      auto gs = get_json("gamestats");
      if (pl) {
        auto st = league::match_stats(*pl, gs ? *gs : nlohmann::json::object(), me);
        if (!st.empty()) {
          if (stats.contains("result")) st["result"] = stats["result"];
          stats = st;
          on_stats_(stats);
        }
      }
    }
    for (const auto& e : league::parse_events(*j)) {
      if (!seen.insert(e.id).second) continue;
      if (auto res = league::game_result(e); !res.empty() && on_stats_) {
        stats["result"] = res;
        log_info("league: game over, {}", res);
        on_stats_(stats);
      }
      // Events from before we started recording (app opened mid-game) are skipped.
      if (std::llround(e.time_s * 1000.0) + clock.offset_ms < 0) continue;
      auto m = league::to_marker(e, me, clock);
      if (!m) continue;
      if (first_batch && e.name == "GameStart") continue;
      on_marker_(*m);
    }
    first_batch = false;
  }
}

}  // namespace gl
