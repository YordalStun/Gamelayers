#include "gl/pack_index.h"
#include <algorithm>
#include <nlohmann/json.hpp>
#include "gl/util.h"

namespace gl::packs {
using nlohmann::json;

std::optional<PackIndex> read_index(std::string_view text) {
  if (text.size() > 2'000'000) return std::nullopt;
  const auto j = json::parse(text, nullptr, false);
  if (!j.is_object() || !j.contains("schema") || j["schema"] != 1 || !j.contains("packs") || !j["packs"].is_array()) return std::nullopt;
  PackIndex x;
  try {
    x.serial = j.value("serial", 0);
    for (auto& p : j["packs"]) {
      if (!p.is_object()) continue;
      StorePack s;
      s.id = p.value("id", "");
      s.name = p.value("name", "");
      s.tells = p.value("tells", "");
      s.sha256 = p.value("sha256", "");
      s.version = p.value("version", 0);
      s.min_build = p.value("min_build", 0);
      s.size = p.value("size", int64_t{0});
      const auto needs = p.value("needs", "");
      s.needs = needs == "steps" ? StorePack::Steps : needs == "switch" ? StorePack::Switch : StorePack::Nothing;
      for (auto& r : p.value("runs", json::array()))
        s.runs.push_back(r.is_string() ? Program{r.get<std::string>(), {}} : Program{r.value("exe", ""), r.value("title", "")});
      const bool good = !s.id.empty() && s.id.size() <= 40 && s.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos;
      if (good && !s.name.empty() && s.version > 0 && s.sha256.size() == 64 && s.size > 0 && s.size < 1'000'000 && !s.runs.empty()) x.packs.push_back(std::move(s));
    }
  } catch (const std::exception&) { return std::nullopt; }
  return x;
}

bool runs(const std::vector<Program>& programs, std::string_view exe, std::string_view title, std::string_view name) {
  const std::string e = to_lower(std::string(exe)), t = to_lower(std::string(title)), n = to_lower(std::string(name));
  return std::any_of(programs.begin(), programs.end(), [&](auto& p) {
    if (to_lower(p.exe) != e) return false;
    const std::string want = to_lower(p.title);
    return want.empty() || t.rfind(want, 0) == 0 || n.rfind(want, 0) == 0;
  });
}

const StorePack* for_game(const std::vector<StorePack>& packs, std::string_view exe, std::string_view title, std::string_view name) {
  const auto it = std::find_if(packs.begin(), packs.end(), [&](auto& p) { return runs(p.runs, exe, title, name); });
  return it == packs.end() ? nullptr : &*it;
}

// Words in small letters, without signs: "NEOTOKYO°" -> "neotokyo", "Counter-Strike:Global" -> "counter strike global".
static std::string plain(std::string_view s) {
  std::string o;
  for (unsigned char c : s) {
    if (c >= 'A' && c <= 'Z') o += (char)(c + 32);
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += (char)c;
    else if (c >= 0x80 || c == '\'') continue;
    else if (!o.empty() && o.back() != ' ') o += ' ';
  }
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}

std::vector<const StorePack*> search(const std::vector<StorePack>& packs, std::string_view typed) {
  const std::string want = plain(typed);
  std::vector<std::pair<int, const StorePack*>> hits;
  for (auto& p : packs) {
    const std::string name = plain(p.name);
    std::string joined, first;  // "counterstrikeglobaloffensive", "csgo"
    for (size_t i = 0; i < name.size(); ++i) {
      if (name[i] != ' ') joined += name[i];
      if (name[i] != ' ' && (i == 0 || name[i - 1] == ' ' || (name[i] >= '0' && name[i] <= '9'))) first += name[i];
    }
    std::string tight;
    for (char c : want) if (c != ' ') tight += c;
    int score = -1;
    if (want.empty() || name.rfind(want, 0) == 0) score = 0;
    else if ((" " + name).find(" " + want) != std::string::npos) score = 1;
    else if (joined.rfind(tight, 0) == 0 || first.rfind(tight, 0) == 0) score = 2;
    else if (joined.find(tight) != std::string::npos) score = 3;
    else {  // every word typed starts a word of the name
      bool all = true;
      for (size_t i = 0; i < want.size() && all;) {
        const size_t e = std::min(want.find(' ', i), want.size());
        all = (" " + name).find(" " + want.substr(i, e - i)) != std::string::npos;
        i = e + 1;
      }
      if (all) score = 4;
    }
    if (score >= 0) hits.push_back({score, &p});
  }
  std::stable_sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first < b.first : to_lower(a.second->name) < to_lower(b.second->name); });
  std::vector<const StorePack*> out;
  for (auto& [n, p] : hits) out.push_back(p);
  return out;
}

}  // namespace gl::packs
