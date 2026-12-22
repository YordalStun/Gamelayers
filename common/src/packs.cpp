#include "gl/packs.h"
#include "gl/util.h"

namespace gl::packs {

const std::vector<Pack>& all() {
  static const std::vector<Pack> p = {
      {"lol", "League of Legends", "League of Legends.exe", "League's Live Client Data API"},
      {"cs2", "Counter-Strike 2", "cs2.exe", "CS2 Game State Integration"},
  };
  return p;
}

const Pack* find(std::string_view id) {
  for (auto& p : all())
    if (p.id == id) return &p;
  return nullptr;
}

bool add_missing(Config& c) {
  bool added = false;
  for (auto& p : all()) {
    bool have = false;
    for (auto& g : c.games) have |= g.id == p.id || to_lower(g.process) == to_lower(p.process);
    if (!have) {
      c.games.push_back(GameEntry{p.id, p.name, p.process, true});
      added = true;
    }
  }
  return added;
}

}  // namespace gl::packs
