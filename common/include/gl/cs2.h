#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/session.h"

namespace gl::cs2 {

// Counter-Strike 2 Game State Integration. CS2 reads every
// game/csgo/cfg/gamestate_integration_*.cfg when it starts, and then POSTs the
// game state as JSON to the address in that file whenever it changes. Ours
// points at a small listener on this PC (127.0.0.1 only).
constexpr int kPort = 29170;
constexpr const char* kCfgName = "gamestate_integration_lobbytapes.cfg";
constexpr const char* kOldCfgName = "gamestate_integration_gamelayers.cfg";  // up to build 104
constexpr const char* kGameProcess = "cs2.exe";

// The cfg file's text. `token` comes back in every POST, so we only accept ours.
std::string gsi_config(int port, const std::string& token);
// The token in an existing cfg of ours, so reinstalling doesn't change it. Empty if none.
std::string token_in_config(const std::string& cfg_text);

// Steam library folders from steamapps/libraryfolders.vdf ("path" entries,
// with the doubled backslashes undone).
std::vector<std::string> steam_libraries(const std::string& vdf_text);
// Where CS2 keeps its cfg folder, inside one Steam library.
std::string cfg_dir_in_library(const std::string& library);

// Lining up friends' recordings of one match. CS2 has no match id, so we use a
// moment everyone in the match sees at once: a round going live after the
// buy time. The key records the map, mode, which round, when it happened on
// this PC's clock (to find the same match) and where it is in the recording
// (to line the videos up without trusting either PC's clock).
struct Anchor {
  std::string map, mode;
  int round = 0;           // 0-based, as CS2 counts
  int64_t unix_ms = 0;     // this PC's clock when the round went live
  int64_t rec_ms = 0;      // recording time when the round went live
};
std::string anchor_key(const Anchor& a);         // "cs2|de_mirage|premier|r0|1766400000000|65000"
std::optional<Anchor> parse_anchor_key(const std::string& key);
// For presence ("who's in a match together"): map and mode only.
std::string presence_key(const std::string& map, const std::string& mode);

// "de_mirage" -> "Mirage", "cs_office" -> "Office", "ar_shoots" -> "Shoots".
std::string map_display_name(const std::string& map);

// Follows the stream of game states for the player on this PC and turns
// changes into markers: kills (and headshots), deaths, assists, 3K/4K/Ace,
// MVPs, bomb plants and defuses, rounds won and lost, and the match result.
// While you're dead the game sends the player you're watching: those changes
// are ignored, and your own totals are compared again when you're back.
class Tracker {
 public:
  struct Out {
    std::vector<Marker> markers;  // time_ms is left at 0: the caller stamps it
    bool stats_changed = false;
    int round_went_live = -1;     // this state is the moment round N's buy time ended
  };
  // `state` is one POST body. Returns nothing for a body with the wrong token.
  Out feed(const nlohmann::json& state, const std::string& token = {});
  // Your line for the Library: map, mode, side, K/D/A, MVPs, score, headshots,
  // rounds won and lost, and "result" (Win/Lose/Tie) once the match is over.
  const nlohmann::json& stats() const { return stats_; }
  bool seen_state() const { return seen_; }
  // The last state had a map loaded (warmup, live or the scoreboard), not the menus.
  bool on_map() const { return on_map_; }
  const std::string& map() const { return map_; }
  const std::string& mode() const { return mode_; }

 private:
  Marker make(const std::string& label, const std::string& weight, const nlohmann::json& detail);
  void reset_match(const std::string& map);
  bool seen_ = false;
  bool on_map_ = false;
  int next_id_ = 0;
  std::string me_;
  std::string map_;
  std::string mode_;
  std::string team_;
  bool have_totals_ = false;
  int64_t kills_ = 0, deaths_ = 0, assists_ = 0, mvps_ = 0;
  int64_t round_kills_ = 0, round_hs_ = 0, headshots_ = 0;
  int last_round_ = -1;
  std::string round_phase_, bomb_, map_phase_;
  int64_t best_multi_this_round_ = 0;
  nlohmann::json stats_ = nlohmann::json::object();
};

}  // namespace gl::cs2
