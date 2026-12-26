#include "gl/league.h"
#include <algorithm>
#include <cmath>
#include <format>
#include "gl/util.h"

namespace gl::league {
using nlohmann::json;

std::vector<Event> parse_events(const json& j) {
  std::vector<Event> out;
  const json* arr = nullptr;
  if (j.is_object() && j.contains("Events") && j["Events"].is_array()) arr = &j["Events"];
  else if (j.is_array()) arr = &j;
  if (!arr) return out;
  for (auto& e : *arr) {
    if (!e.is_object()) continue;
    Event ev;
    ev.id = e.value("EventID", -1);
    ev.name = e.value("EventName", "");
    ev.time_s = e.contains("EventTime") && e["EventTime"].is_number() ? e["EventTime"].get<double>() : 0.0;
    ev.raw = e;
    if (ev.id >= 0 && !ev.name.empty()) out.push_back(std::move(ev));
  }
  return out;
}

std::optional<double> parse_game_time(const json& g) {
  if (g.is_object() && g.contains("gameTime") && g["gameTime"].is_number()) return g["gameTime"].get<double>();
  return std::nullopt;
}

std::string parse_active_player(const json& b) {
  if (b.is_string()) return b.get<std::string>();
  if (b.is_object()) {
    if (b.contains("riotId") && b["riotId"].is_string()) return b["riotId"].get<std::string>();
    if (b.contains("summonerName") && b["summonerName"].is_string()) return b["summonerName"].get<std::string>();
  }
  return {};
}

static std::string base_name(std::string_view s) {
  auto p = s.find('#');
  return to_lower(trim(std::string(p == std::string_view::npos ? s : s.substr(0, p))));
}

bool same_player(std::string_view a, std::string_view b) {
  auto x = base_name(a), y = base_name(b);
  return !x.empty() && x == y;
}

void Clock::sync(double game_time_s, int64_t rec_elapsed_ms) {
  offset_ms = rec_elapsed_ms - static_cast<int64_t>(std::llround(game_time_s * 1000.0));
  synced = true;
}
int64_t Clock::to_rec_ms(double t) const {
  int64_t ms = static_cast<int64_t>(std::llround(t * 1000.0)) + offset_ms;
  return ms < 0 ? 0 : ms;
}

static std::string str(const json& r, const char* k) {
  return r.contains(k) && r[k].is_string() ? r[k].get<std::string>() : std::string{};
}
static bool truthy(const json& r, const char* k) {
  if (!r.contains(k)) return false;
  if (r[k].is_boolean()) return r[k].get<bool>();
  if (r[k].is_string()) return to_lower(r[k].get<std::string>()) == "true";
  return false;
}

std::optional<Marker> to_marker(const Event& e, const std::string& me, const Clock& clock) {
  const json& r = e.raw;
  Marker m;
  m.id = std::format("lol_{}", e.id);
  m.time_ms = clock.to_rec_ms(e.time_s);
  m.source = MarkerSource::Api;
  m.detail = {{"game", "lol"}, {"event", e.name}, {"event_id", e.id}, {"game_time_s", e.time_s}};
  auto mine = [&](const char* key) { return same_player(str(r, key), me); };

  if (e.name == "ChampionKill") {
    std::string victim = str(r, "VictimName"), killer = str(r, "KillerName");
    m.detail["killer"] = killer;
    m.detail["victim"] = victim;
    if (mine("KillerName")) { m.label = "Kill"; m.weight = "high"; return m; }
    if (mine("VictimName")) { m.label = "Death"; return m; }
    if (r.contains("Assisters") && r["Assisters"].is_array())
      for (auto& a : r["Assisters"])
        if (a.is_string() && same_player(a.get<std::string>(), me)) { m.label = "Assist"; return m; }
    return std::nullopt;
  }
  if (e.name == "Multikill" && mine("KillerName")) {
    int streak = r.value("KillStreak", 2);
    static const char* names[] = {"Double kill", "Triple kill", "Quadra kill", "Pentakill"};
    m.label = names[std::clamp(streak, 2, 5) - 2];
    m.weight = "high";
    m.detail["streak"] = streak;
    return m;
  }
  if (e.name == "FirstBlood" && mine("Recipient")) { m.label = "First blood"; m.weight = "high"; return m; }
  if (e.name == "Ace") {
    if (mine("Acer")) { m.label = "Ace"; m.weight = "high"; return m; }
    m.label = "Ace";
    m.detail["team"] = str(r, "AcingTeam");
    return m;
  }
  struct Obj { const char* event; const char* label; };
  static const Obj objs[] = {{"DragonKill", "Dragon"}, {"BaronKill", "Baron"}, {"HeraldKill", "Herald"},
                             {"AtakhanKill", "Atakhan"}, {"HordeKill", "Voidgrubs"}};
  for (auto& o : objs) {
    if (e.name != o.event) continue;
    bool stolen = truthy(r, "Stolen");
    m.label = std::string(o.label) + (stolen ? " steal" : "");
    if (e.name == "DragonKill" && !str(r, "DragonType").empty()) m.detail["dragon"] = str(r, "DragonType");
    m.detail["killer"] = str(r, "KillerName");
    m.detail["stolen"] = stolen;
    m.weight = mine("KillerName") ? "high" : "normal";
    return m;
  }
  if ((e.name == "TurretKilled" || e.name == "InhibKilled" || e.name == "FirstBrick") && mine("KillerName")) {
    m.label = e.name == "InhibKilled" ? "Inhibitor" : e.name == "FirstBrick" ? "First turret" : "Turret";
    return m;
  }
  if (e.name == "GameEnd") {
    std::string res = str(r, "Result");
    m.label = res == "Win" ? "Victory" : res == "Lose" ? "Defeat" : "Game end";
    return m;
  }
  return std::nullopt;
}

namespace {
std::string str_of(const json& o, const char* k) {
  return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}
int64_t int_of(const json& o, const char* k) {
  return o.is_object() && o.contains(k) && o[k].is_number() ? (int64_t)std::llround(o[k].get<double>()) : 0;
}
}  // namespace

json match_stats(const json& players, const json& gamestats, const std::string& me) {
  if (!players.is_array() || me.empty()) return json::object();
  const json* mine = nullptr;
  for (const auto& p : players) {
    if (!p.is_object()) continue;
    if (same_player(str_of(p, "riotId"), me) || same_player(str_of(p, "summonerName"), me)) { mine = &p; break; }
  }
  if (!mine) return json::object();
  const json& p = *mine;
  const json sc = p.contains("scores") && p["scores"].is_object() ? p["scores"] : json::object();
  const std::string team = str_of(p, "team");
  int64_t team_kills = 0;
  for (const auto& o : players)
    if (o.is_object() && str_of(o, "team") == team && o.contains("scores")) team_kills += int_of(o["scores"], "kills");
  json out = {{"champion", str_of(p, "championName")},
              {"kills", int_of(sc, "kills")},
              {"deaths", int_of(sc, "deaths")},
              {"assists", int_of(sc, "assists")},
              {"cs", int_of(sc, "creepScore")},
              {"wards", std::llround(sc.is_object() && sc.contains("wardScore") && sc["wardScore"].is_number() ? sc["wardScore"].get<double>() : 0.0)},
              {"level", int_of(p, "level")},
              {"team", team},
              {"team_kills", team_kills}};
  if (auto m = str_of(gamestats, "gameMode"); !m.empty()) out["mode"] = m;
  if (auto t = parse_game_time(gamestats)) out["game_time_s"] = std::llround(*t);
  return out;
}

std::string game_result(const Event& e) {
  if (e.name != "GameEnd") return {};
  std::string r = str_of(e.raw, "Result");
  return r == "Win" || r == "Lose" ? r : std::string();
}

}  // namespace gl::league
