#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "gl/pack_engine.h"

namespace gl::packs {

// packs/index.json in our repository: every pack there is, made by tools/make-pack-index.py.
struct StorePack {
  std::string id, name, tells, sha256;
  enum Needs { Nothing, Switch, Steps } needs = Nothing;  // works by itself; the app sets it; the player does, with a guide
  int version = 0, min_build = 0;
  int64_t size = 0;
  std::vector<Program> runs;
};
struct PackIndex {
  int serial = 0;  // goes up with every change: the newest of two lists
  std::vector<StorePack> packs;
};
std::optional<PackIndex> read_index(std::string_view text);  // packs it can't read are left out

// The pack for a running game. title: its window's, name: what Steam calls it. A pack that wants a title
// (javaw.exe is a hundred programs) finds it at the start of either of them.
bool runs(const std::vector<Program>& programs, std::string_view exe, std::string_view title, std::string_view name);
const StorePack* for_game(const std::vector<StorePack>& packs, std::string_view exe, std::string_view title, std::string_view name);

// Everything whose name, or part of it, is typed: "dirt ral", "csgo", "poe 2". Best first; all for nothing typed.
std::vector<const StorePack*> search(const std::vector<StorePack>& packs, std::string_view typed);

}  // namespace gl::packs
