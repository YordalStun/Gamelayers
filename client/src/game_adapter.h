#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <nlohmann/json.hpp>
#include "gl/session.h"

namespace gl {

// A game pack's live side: while its game is recorded it listens to the game
// and turns what happens into markers and match stats for the Library.
class GameAdapter {
 public:
  using ElapsedFn = std::function<int64_t()>;
  using MarkerFn = std::function<void(const Marker&)>;
  using StatsFn = std::function<void(const nlohmann::json&)>;
  virtual ~GameAdapter() = default;
  virtual void start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) = 0;
  virtual void stop() = 0;
  virtual bool connected() const = 0;
  // Same for everyone in the match, so friends' recordings line up. Empty if unknown.
  virtual std::string match_key() const { return {}; }
  // For presence (who's in a match together); usually the match key.
  virtual std::string presence_key() const { return match_key(); }
  // For the status line: "League events on" / "waiting for CS2 events".
  virtual std::wstring short_name() const = 0;
  // Games that stay open between matches (CS2): record one match at a time.
  // in_match: a map is loaded. match_over: we were on a map and have been back
  // in the menus for a few seconds.
  virtual bool records_per_match() const { return false; }
  virtual bool in_match() const { return true; }
  virtual bool match_over() const { return false; }
};

// Packs whose game stays open between matches: recorded one match at a time.
bool pack_records_per_match(const std::string& game_id);

// The adapter for a game pack id ("lol", "cs2"), or nullptr for games without one.
std::unique_ptr<GameAdapter> make_adapter(const std::string& game_id);

// Things a pack needs set up before its game starts (CS2's config file).
// Safe to call at every start-up; logs what it did. Returns a line for the
// user when they need to do something (restart the game), else empty.
std::wstring prepare_packs();

}  // namespace gl
