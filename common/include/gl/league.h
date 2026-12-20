#pragma once
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/session.h"

namespace gl::league {

// League of Legends Live Client Data API (local, while a match runs):
//   https://127.0.0.1:2999/liveclientdata/eventdata
//   https://127.0.0.1:2999/liveclientdata/activeplayername
//   https://127.0.0.1:2999/liveclientdata/gamestats
constexpr const char* kHost = "127.0.0.1";
constexpr int kPort = 2999;
constexpr const char* kGameProcess = "League of Legends.exe";

struct Event {
  int id = -1;
  std::string name;   // "ChampionKill", "Multikill", ...
  double time_s = 0;  // game clock
  nlohmann::json raw;
};

std::vector<Event> parse_events(const nlohmann::json& eventdata);
std::optional<double> parse_game_time(const nlohmann::json& gamestats);
std::string parse_active_player(const nlohmann::json& body);  // string or {"riotId":..}

// Riot IDs come as "Name#TAG" in some places and "Name" in others.
bool same_player(std::string_view a, std::string_view b);

// Maps the game clock to recording time. Synced from a poll where we know both.
struct Clock {
  bool synced = false;
  int64_t offset_ms = 0;  // rec_ms = game_ms + offset_ms
  void sync(double game_time_s, int64_t rec_elapsed_ms);
  int64_t to_rec_ms(double game_time_s) const;
};

// Turns one event into a marker for this player, or nothing if it isn't worth one.
std::optional<Marker> to_marker(const Event& e, const std::string& active_player, const Clock& clock);

// Your line in the match, for the Library: champion, K/D/A, CS, level, team,
// team kills and mode, from /liveclientdata/playerlist and /gamestats.
// Empty object if you aren't in the list. Safe on any input.
nlohmann::json match_stats(const nlohmann::json& playerlist, const nlohmann::json& gamestats,
                           const std::string& active_player);
// "Win" / "Lose" from a GameEnd event, else empty.
std::string game_result(const Event& e);

}  // namespace gl::league
