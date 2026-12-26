#include "gl/deadlock.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace gl::deadlock {
using nlohmann::json;
namespace {

std::optional<int64_t> whole(const json& j, const char* key) {
  if (!j.is_object()) return std::nullopt;
  const auto i = j.find(key);
  if (i == j.end() || !i->is_number()) return std::nullopt;
  const double v = i->get<double>();
  return std::abs(v) < 1e15 ? std::optional((int64_t)v) : std::nullopt;
}

const json& list(const json& j, const char* key) {
  static const json none = json::array();
  if (!j.is_object()) return none;
  const auto i = j.find(key);
  return i != j.end() && i->is_array() ? *i : none;
}

constexpr int64_t kLongestWait = 240;  // for everyone to load, seconds
}  // namespace

std::vector<Played> during(const json& history, int64_t from_ms, int64_t to_ms, double server_s) {
  std::vector<Played> out;
  if (!history.is_array()) return out;
  for (auto& x : history) {
    const auto id = whole(x, "match_id"), at = whole(x, "start_time"), took = whole(x, "match_duration_s");
    if (!id || !at || !took || *id <= 0 || *took < 0) continue;
    const int64_t begins = *at * 1000 + (int64_t)(server_s * 1000), ends = begins + (*took + kLongestWait) * 1000;
    if (ends < from_ms || begins > to_ms) continue;
    // Over before the recording began, as good as sure: a normal wait is a minute.
    if (begins + (*took + 45) * 1000 < from_ms) continue;
    if (std::none_of(out.begin(), out.end(), [&](auto& p) { return p.id == *id; })) out.push_back({*id, *at, *took});
  }
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.start_s < b.start_s; });
  if (out.size() > 40) out.resize(40);
  return out;
}

std::string clock_question() { return "SELECT MAX(\"m_pGameRules__m_flGameStartTime\") AS g FROM CCitadelGameRulesProxy"; }

// The answer is a zstd file. One this short is never really packed: it holds the text as it is.
std::optional<double> clock_answer(std::string_view f) {
  auto byte = [&](size_t i) { return (uint32_t)(uint8_t)f[i]; };
  std::string text;
  if (f.size() >= 4 && byte(0) == 0x28 && byte(1) == 0xB5 && byte(2) == 0x2F && byte(3) == 0xFD) {
    if (f.size() < 9 || f.size() > 4096) return std::nullopt;
    const uint32_t d = byte(4);
    size_t at = 5;
    if (!(d & 0x20)) ++at;                                                       // how far back it may look
    constexpr size_t dict[] = {0, 1, 2, 4};
    at += dict[d & 3];
    at += (d >> 6) == 0 ? ((d & 0x20) ? 1 : 0) : (d >> 6) == 1 ? 2 : (d >> 6) == 2 ? 4 : 8;  // how long it is
    for (bool last = false; !last;) {
      if (at + 3 > f.size()) return std::nullopt;
      const uint32_t h = byte(at) | byte(at + 1) << 8 | byte(at + 2) << 16;
      at += 3;
      last = h & 1;
      const size_t n = h >> 3;
      if ((h >> 1 & 3) != 0 || at + n > f.size()) return std::nullopt;
      text += f.substr(at, n);
      at += n;
    }
  } else {
    text = f.substr(0, 4096);
  }
  const auto j = json::parse(text.substr(0, text.find('\n')), nullptr, false);
  if (!j.is_object() || !j.contains("g") || !j["g"].is_number()) return std::nullopt;
  const double g = j["g"].get<double>();
  return g > 0 && g < 3600 ? std::optional(g) : std::nullopt;
}

std::optional<Match> read_match(const json& answer, int64_t account, std::optional<int64_t> zero_ms, int64_t length_ms) {
  const json& m = answer.is_object() && answer.contains("match_info") ? answer["match_info"] : answer;
  const auto id = whole(m, "match_id");
  const json* me = nullptr;
  for (auto& p : list(m, "players")) if (whole(p, "account_id") == account) me = &p;
  if (!id || !me) return std::nullopt;
  Match out;
  out.kills = whole(*me, "kills").value_or(0);
  out.deaths = whole(*me, "deaths").value_or(0);
  out.assists = whole(*me, "assists").value_or(0);
  out.hero = whole(*me, "hero_id").value_or(0);
  const auto team = whole(*me, "team"), winner = whole(m, "winning_team"), took = whole(m, "duration_s"), slot = whole(*me, "player_slot");
  if (team && winner && (*winner == 0 || *winner == 1)) out.won = *team == *winner;
  if (!zero_ms) return out;

  // Its times are on the match clock, in whole seconds, and that clock stands still in a pause.
  std::vector<std::pair<int64_t, int64_t>> pauses;
  for (auto& p : list(m, "match_pauses"))
    if (const auto t = whole(p, "game_time_s"), n = whole(p, "pause_duration_s"); t && n && *n > 0) pauses.push_back({*t, *n});
  auto at = [&](int64_t clock_s) {
    int64_t ms = *zero_ms + clock_s * 1000 + 500;
    for (auto& [t, n] : pauses) if (t <= clock_s) ms += n * 1000 + 500;
    return ms;
  };
  auto mark = [&](int64_t clock_s, const std::string& label, bool high, const char* kind) {
    const int64_t ms = at(clock_s);
    if (ms < 0 || ms > length_ms) return;
    Marker k;
    k.id = std::format("dl_{}_{}_{}", *id, kind, clock_s);
    for (int n = 2; std::any_of(out.marks.begin(), out.marks.end(), [&](auto& x) { return x.id == k.id; }); ++n) k.id = std::format("dl_{}_{}_{}_{}", *id, kind, clock_s, n);
    k.time_ms = ms;
    k.source = MarkerSource::Api;
    k.label = label;
    k.weight = high ? "high" : "normal";
    k.detail = {{"kind", kind}, {"clock_s", clock_s}};
    out.marks.push_back(std::move(k));
  };
  std::vector<int64_t> kills;
  for (auto& p : list(m, "players"))
    for (auto& d : list(p, "death_details")) {
      const auto t = whole(d, "game_time_s");
      if (!t || *t < 0) continue;
      if (&p == me) mark(*t, "Died", false, "death");
      else if (slot && whole(d, "killer_player_slot") == slot) kills.push_back(*t);
    }
  std::sort(kills.begin(), kills.end());
  // As in the other games: close after each other they belong together.
  static const char* const names[] = {"Kill", "Double kill", "Triple kill", "Quad kill", "Penta kill", "Team wipe"};
  int row = 0;
  for (size_t i = 0; i < kills.size(); ++i) {
    row = i && kills[i] - kills[i - 1] <= 12 ? std::min(row + 1, 5) : 0;
    mark(kills[i], names[row], true, "kill");
  }
  if (took && out.won) mark(*took, *out.won ? "Won the match" : "Lost the match", *out.won, "end");
  std::sort(out.marks.begin(), out.marks.end(), [](auto& a, auto& b) { return a.time_ms < b.time_ms; });
  return out;
}

}  // namespace gl::deadlock
