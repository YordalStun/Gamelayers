#include "gl/cs2.h"
#include <algorithm>
#include <cctype>
#include <format>
#include "gl/util.h"

namespace gl::cs2 {
using nlohmann::json;

std::string gsi_config(int port, const std::string& token) {
  return std::format(
      "\"Lobby Tapes\"\n"
      "{{\n"
      "  \"uri\" \"http://127.0.0.1:{}/\"\n"
      "  \"timeout\" \"1.1\"\n"
      "  \"buffer\" \"0.0\"\n"
      "  \"throttle\" \"0.1\"\n"
      "  \"heartbeat\" \"10.0\"\n"
      "  \"auth\"\n"
      "  {{\n"
      "    \"token\" \"{}\"\n"
      "  }}\n"
      "  \"data\"\n"
      "  {{\n"
      "    \"provider\" \"1\"\n"
      "    \"map\" \"1\"\n"
      "    \"round\" \"1\"\n"
      "    \"player_id\" \"1\"\n"
      "    \"player_state\" \"1\"\n"
      "    \"player_match_stats\" \"1\"\n"
      "  }}\n"
      "}}\n",
      port, token);
}

// Next quoted string at or after `pos`; moves `pos` past it.
static std::optional<std::string> quoted(const std::string& t, size_t& pos) {
  size_t a = t.find('"', pos);
  if (a == std::string::npos) return std::nullopt;
  std::string out;
  size_t i = a + 1;
  for (; i < t.size() && t[i] != '"'; ++i) {
    if (t[i] == '\\' && i + 1 < t.size()) ++i;  // VDF escapes: \\ and \"
    out += t[i];
  }
  if (i >= t.size()) return std::nullopt;
  pos = i + 1;
  return out;
}

std::string token_in_config(const std::string& t) {
  size_t pos = 0;
  while (auto k = quoted(t, pos)) {
    if (to_lower(*k) == "token") {
      auto v = quoted(t, pos);
      return v ? *v : std::string();
    }
  }
  return {};
}

std::vector<std::string> steam_libraries(const std::string& t) {
  std::vector<std::string> out;
  size_t pos = 0;
  while (auto k = quoted(t, pos)) {
    if (to_lower(*k) != "path") continue;
    auto v = quoted(t, pos);
    if (!v) break;
    if (!v->empty() && std::find(out.begin(), out.end(), *v) == out.end()) out.push_back(*v);
  }
  return out;
}

std::string cfg_dir_in_library(const std::string& lib) {
  std::string base = lib;
  while (!base.empty() && (base.back() == '\\' || base.back() == '/')) base.pop_back();
  return base + "\\steamapps\\common\\Counter-Strike Global Offensive\\game\\csgo\\cfg";
}

std::string map_display_name(const std::string& map) {
  std::string m = map;
  if (auto slash = m.find_last_of("/\\"); slash != std::string::npos) m = m.substr(slash + 1);
  if (auto us = m.find('_'); us != std::string::npos && us <= 3) m = m.substr(us + 1);
  std::string out;
  bool up = true;
  for (char c : m) {
    if (c == '_') { out += ' '; up = true; continue; }
    out += up ? (char)std::toupper((unsigned char)c) : c;
    up = false;
  }
  return out.empty() ? map : out;
}

namespace {
std::string s_of(const json& o, const char* k) {
  return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}
int64_t i_of(const json& o, const char* k, int64_t def = 0) {
  if (!o.is_object() || !o.contains(k)) return def;
  if (o[k].is_number()) return o[k].get<int64_t>();
  if (o[k].is_string()) try { return std::stoll(o[k].get<std::string>()); } catch (...) {}
  return def;
}
const json& obj(const json& o, const char* k) {
  static const json empty = json::object();
  return o.is_object() && o.contains(k) && o[k].is_object() ? o[k] : empty;
}
}  // namespace

std::string anchor_key(const Anchor& a) {
  return std::format("cs2|{}|{}|r{}|{}|{}", a.map, a.mode, a.round, a.unix_ms, a.rec_ms);
}

std::optional<Anchor> parse_anchor_key(const std::string& key) {
  std::vector<std::string> f;
  size_t p = 0;
  for (;;) {
    size_t q = key.find('|', p);
    f.push_back(key.substr(p, q == std::string::npos ? std::string::npos : q - p));
    if (q == std::string::npos) break;
    p = q + 1;
  }
  if (f.size() != 6 || f[0] != "cs2" || f[1].empty() || f[3].size() < 2 || f[3][0] != 'r') return std::nullopt;
  Anchor a;
  a.map = f[1];
  a.mode = f[2];
  try {
    a.round = std::stoi(f[3].substr(1));
    a.unix_ms = std::stoll(f[4]);
    a.rec_ms = std::stoll(f[5]);
  } catch (...) {
    return std::nullopt;
  }
  return a;
}

std::string presence_key(const std::string& map, const std::string& mode) {
  return map.empty() ? std::string() : std::format("cs2|{}|{}", map, mode);
}

Marker Tracker::make(const std::string& label, const std::string& weight, const json& detail) {
  Marker m;
  m.id = std::format("cs2_{}", next_id_++);
  m.source = MarkerSource::Api;
  m.label = label;
  m.weight = weight;
  m.detail = detail;
  m.detail["game"] = "cs2";
  if (last_round_ >= 0) m.detail["round"] = last_round_ + 1;
  return m;
}

void Tracker::reset_match(const std::string& map) {
  map_ = map;
  mode_.clear();
  have_totals_ = false;
  kills_ = deaths_ = assists_ = mvps_ = 0;
  round_kills_ = round_hs_ = headshots_ = 0;
  best_multi_this_round_ = 0;
  last_round_ = -1;
  round_phase_.clear();
  bomb_.clear();
  map_phase_.clear();
  stats_ = json::object();
}

Tracker::Out Tracker::feed(const json& st, const std::string& token) {
  Out out;
  if (!st.is_object()) return out;
  if (!token.empty() && s_of(obj(st, "auth"), "token") != token) return out;
  seen_ = true;
  const json& prov = obj(st, "provider");
  const json& map = obj(st, "map");
  const json& round = obj(st, "round");
  const json& pl = obj(st, "player");
  if (auto id = s_of(prov, "steamid"); !id.empty()) me_ = id;

  // In the menus there is no map: nothing to follow.
  const std::string map_name = s_of(map, "name");
  on_map_ = !map_name.empty();
  if (map_name.empty()) return out;
  const int map_round = (int)i_of(map, "round", -1);
  // A new match: another map, or the round count went back to the start.
  if (map_name != map_ || (last_round_ > 2 && map_round >= 0 && map_round < last_round_ - 1)) reset_match(map_name);

  const std::string map_phase = s_of(map, "phase");  // warmup | live | intermission | gameover
  const bool live = map_phase == "live" || map_phase == "intermission" || map_phase == "gameover";
  const bool mine = !me_.empty() && s_of(pl, "steamid") == me_;
  if (mine) {
    if (auto t = s_of(pl, "team"); !t.empty()) team_ = t;
  }

  // Your own kills, deaths and so on. match_stats are the match totals; the
  // round's kills and headshot kills come from player.state.
  if (mine && pl.contains("match_stats")) {
    const json& ms = obj(pl, "match_stats");
    const json& ps = obj(pl, "state");
    const int64_t k = i_of(ms, "kills"), d = i_of(ms, "deaths"), a = i_of(ms, "assists"), mvp = i_of(ms, "mvps");
    const int64_t rk = i_of(ps, "round_kills"), rhs = i_of(ps, "round_killhs");
    if (!have_totals_ || !live) {
      // First look (app started mid-match) or warmup: just learn where we are.
      have_totals_ = live;
      kills_ = k; deaths_ = d; assists_ = a; mvps_ = mvp;
      round_kills_ = rk; round_hs_ = rhs;
    } else {
      int64_t new_hs = std::max<int64_t>(0, rhs - (rk < round_kills_ ? 0 : round_hs_));
      const int64_t new_kills = std::max<int64_t>(0, k - kills_);
      for (int64_t i = 0; i < new_kills; ++i) {
        const bool hs = i < new_hs;
        out.markers.push_back(make(hs ? "Headshot" : "Kill", "high", {{"event", "kill"}, {"headshot", hs}}));
      }
      headshots_ += std::min(new_hs, new_kills);
      if (rk >= 3 && rk > best_multi_this_round_) {
        static const char* names[] = {"3K", "4K", "Ace"};
        out.markers.push_back(make(names[std::min<int64_t>(rk, 5) - 3], "high", {{"event", "multikill"}, {"kills", rk}}));
        best_multi_this_round_ = rk;
      }
      for (int64_t i = 0; i < d - deaths_; ++i) out.markers.push_back(make("Death", "normal", {{"event", "death"}}));
      for (int64_t i = 0; i < a - assists_; ++i) out.markers.push_back(make("Assist", "normal", {{"event", "assist"}}));
      if (mvp > mvps_) out.markers.push_back(make("MVP", "high", {{"event", "mvp"}}));
      if (k != kills_ || d != deaths_ || a != assists_ || mvp != mvps_) out.stats_changed = true;
      kills_ = std::max(kills_, k); deaths_ = std::max(deaths_, d); assists_ = std::max(assists_, a);
      mvps_ = std::max(mvps_, mvp);
      round_kills_ = rk; round_hs_ = rhs;
    }
    stats_["score"] = i_of(ms, "score");
  }

  // The round: bomb and result. These come whoever you're watching.
  const std::string rphase = s_of(round, "phase");  // freezetime | live | over
  const std::string bomb = s_of(round, "bomb");     // planted | defused | exploded
  if (live && bomb != bomb_ && !bomb.empty()) {
    static const std::pair<const char*, const char*> b[] = {
        {"planted", "Bomb planted"}, {"defused", "Bomb defused"}, {"exploded", "Bomb exploded"}};
    for (auto& [k, label] : b)
      if (bomb == k) out.markers.push_back(make(label, "normal", {{"event", "bomb"}, {"bomb", bomb}}));
  }
  if (live && rphase == "over" && round_phase_ != "over") {
    const std::string win = s_of(round, "win_team");  // CT | T
    if (!win.empty() && !team_.empty()) {
      const bool won = win == team_;
      out.markers.push_back(make(won ? "Round won" : "Round lost", "normal", {{"event", "round"}, {"win_team", win}}));
    }
  }
  if (map_phase == "live" && rphase == "live" && round_phase_ == "freezetime" && map_round >= 0)
    out.round_went_live = map_round;
  if (rphase == "freezetime" || (rphase == "live" && round_phase_ == "over")) best_multi_this_round_ = 0;
  if (!rphase.empty()) round_phase_ = rphase;
  if (!bomb.empty() || rphase == "freezetime") bomb_ = bomb;
  if (map_round >= 0) last_round_ = map_round;

  // The scoreboard and, at the end, the result.
  const int64_t ct = i_of(obj(map, "team_ct"), "score"), t = i_of(obj(map, "team_t"), "score");
  const std::string mode = s_of(map, "mode");
  if (!mode.empty()) mode_ = mode;
  json s = stats_;
  s["map"] = map_name;
  s["map_name"] = map_display_name(map_name);
  if (!mode.empty()) s["mode"] = mode;
  if (!team_.empty()) {
    s["team"] = team_;
    s["rounds_won"] = team_ == "CT" ? ct : t;
    s["rounds_lost"] = team_ == "CT" ? t : ct;
  }
  if (have_totals_) {
    s["kills"] = kills_; s["deaths"] = deaths_; s["assists"] = assists_;
    s["mvps"] = mvps_; s["headshots"] = headshots_;
  }
  if (map_phase == "gameover" && map_phase_ != "gameover" && !team_.empty()) {
    const int64_t us = team_ == "CT" ? ct : t, them = team_ == "CT" ? t : ct;
    const std::string res = us > them ? "Win" : us < them ? "Lose" : "Tie";
    s["result"] = res;
    out.markers.push_back(make(res == "Win" ? "Victory" : res == "Lose" ? "Defeat" : "Draw", "normal",
                               {{"event", "match_end"}, {"score", std::format("{}-{}", us, them)}}));
  }
  if (!map_phase.empty()) map_phase_ = map_phase;
  if (s != stats_) { stats_ = s; out.stats_changed = true; }
  return out;
}

}  // namespace gl::cs2
