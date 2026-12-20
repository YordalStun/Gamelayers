#include "league_adapter.h"
#include <windows.h>
#include <cmath>
#include <optional>
#include <set>
#include "gl/log.h"
#include "http.h"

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

void LeagueAdapter::start(ElapsedFn elapsed, MarkerFn on_marker) {
  stop();
  elapsed_ = std::move(elapsed);
  on_marker_ = std::move(on_marker);
  stop_ = false;
  th_ = std::thread([this] { run(); });
}

void LeagueAdapter::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
  connected_ = false;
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
    for (const auto& e : league::parse_events(*j)) {
      if (!seen.insert(e.id).second) continue;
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
