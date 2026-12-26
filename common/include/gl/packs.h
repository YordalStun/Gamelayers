#pragma once
#include <string>
#include <string_view>
#include <vector>
#include "gl/config.h"

namespace gl::packs {

// A game pack: a game we know properly. It is recorded by itself, and its own
// events (kills, deaths, rounds, objectives) become markers. Games without a
// pack are still recorded, with markers by hotkey only.
struct Pack {
  std::string id;        // "lol", "cs2": folder names and Library groups use it
  std::string name;      // "Counter-Strike 2"
  std::string process;   // "cs2.exe"
  std::string events;    // how events reach us, for Settings: "Live Client Data API"
};

const std::vector<Pack>& all();
const Pack* find(std::string_view id);

// Adds the built-in packs a config doesn't list yet (older settings files,
// or a pack added in a newer build), enabled. Never removes or re-enables one.
// Returns true if anything was added.
bool add_missing(Config& c);

}  // namespace gl::packs
