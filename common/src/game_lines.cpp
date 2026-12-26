#include <algorithm>
#include <format>
#include <unordered_map>
#include "gl/games.h"
#include "gl/util.h"

namespace gl::games {

namespace {

struct Row { const char* names; const char* lines; };
constexpr Row kRows[] = {
#define G(names, lines) {names, lines},
#include "game_lines.inc"
#undef G
};

std::vector<std::string_view> split(std::string_view s) {
  std::vector<std::string_view> out;
  for (size_t at = 0; at <= s.size();) {
    const size_t bar = std::min(s.find('|', at), s.size());
    out.push_back(s.substr(at, bar - at));
    at = bar + 1;
  }
  return out;
}

// "EA SPORTS FC\u2122 27" and "ea sports fc 27" are one game: lower case, letters
// and digits only, without the marks shops put behind a name.
std::string key(std::string_view name) {
  static constexpr std::string_view drop[] = {"\u2122", "\u00AE", "\u00A9", "\u00B0", "\u2019", "\u2018", "\u2013", "\u2014"};
  std::string out;
  for (size_t i = 0; i < name.size();) {
    const unsigned char c = (unsigned char)name[i];
    if (c < 0x80) {
      if (c >= 'A' && c <= 'Z') out += (char)(c + 32);
      else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += (char)c;
      ++i;
      continue;
    }
    size_t skip = 0;
    for (auto d : drop)
      if (name.substr(i, d.size()) == d) skip = d.size();
    if (skip) i += skip;
    else out += name[i++];
  }
  return out;
}

// Programs a shop sells next to its games. Also by the start of the name, for
// the ones with a year behind it.
constexpr std::string_view kTools[] = {"Wallpaper Engine", "Crosshair X", "CrosshairX", "OBS Studio", "Blender", "3DMark", "Movavi Video", "LIV", "Google Earth VR", "YouTube VR",
                                       "SKYBOX VR Video Player", "VeeR VR", "SteamVR"};

const std::unordered_map<std::string, size_t>& by_key() {
  static const auto map = [] {
    std::unordered_map<std::string, size_t> m;
    for (size_t i = 0; i < all_lines().size(); ++i)
      for (auto n : all_lines()[i].names) m.try_emplace(key(n), i);
    return m;
  }();
  return map;
}

// What may follow a game's name without making it another game: a version
// number ("Minecraft 1.21.4"), or words for a build of the same thing.
bool same_game(std::string_view rest) {
  while (!rest.empty() && (rest[0] == ' ' || rest[0] == '*')) rest.remove_prefix(1);
  if (rest.empty()) return true;
  if ((rest[0] >= '0' && rest[0] <= '9') || rest[0] == '(' || rest[0] == '-') return true;
  const std::string l = to_lower(std::string(rest));
  for (auto w : {"player", "client", "beta", "demo", "playtest", "public test", "edition", "remastered", "launcher"})
    if (l.starts_with(w)) return true;
  return false;
}

}  // namespace

const std::vector<Lines>& all_lines() {
  static const auto all = [] {
    std::vector<Lines> v;
    for (auto& r : kRows) v.push_back({split(r.names), split(r.lines)});
    return v;
  }();
  return all;
}

bool is_tool(std::string_view name) {
  const std::string k = key(name);
  for (auto t : kTools)
    if (const auto tk = key(t); k == tk || (tk.size() > 6 && k.starts_with(tk))) return true;
  return false;
}

const Lines* lines_for(std::string_view game) {
  const auto& map = by_key();
  if (auto it = map.find(key(game)); it != map.end()) return &all_lines()[it->second];
  // "Minecraft 1.21.4 - Singleplayer": the longest name it starts with.
  for (size_t n = game.size(); n >= 5; --n) {
    const auto head = game.substr(0, n);
    const char last = head.back();
    if (last == ' ' || !same_game(game.substr(n))) continue;
    if (auto it = map.find(key(head)); it != map.end()) return &all_lines()[it->second];
  }
  return nullptr;
}

std::string recordings_text(std::string_view game, int count, int64_t day) {
  const Lines* l = count > 0 ? lines_for(game) : nullptr;
  if (!l) return count == 1 ? "1 recording" : std::format("{} recordings", count);
  // A step of 7 through 10 lines: another one every day, and every one in ten
  // days. Where a game starts depends on its name, so they don't move together.
  uint64_t start = 0;
  for (unsigned char c : l->names[0]) start = start * 31 + c;
  const auto& line = l->lines[(start + 7 * (uint64_t)std::max<int64_t>(0, day)) % l->lines.size()];
  return count == 1 ? std::format("First of many {}", line) : std::format("{} {}", count, line);
}

}  // namespace gl::games
