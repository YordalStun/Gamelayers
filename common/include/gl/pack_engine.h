#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/pack_expr.h"
#include "gl/session.h"

namespace gl::packs {

// A downloaded game pack (packs/<id>/pack.json, see GAME_PACKS.md). Only data: where the game says what
// happens, how to read it, and which of it is a moment. The app does the reading.

struct Take {              // one value out of what came in
  std::string name;        // "speed", used as "car.speed"
  std::string pointer;     // JSON: "/player/speed", or "/players/[name=%me%]/goals" for the one in a list whose name is me
  std::string type;        // bytes: u8 i8 u16 i16 u32 i32 u64 f32 f64, str16 (16 letters), wstr16
  int64_t offset = 0;
  int64_t stride = 0;      // one of many alike: this much further ...
  Expr at;                 // ... times this
};

struct Read {
  std::string as, of;      // its name, and the source it comes from
  std::vector<Take> take;
  Expr when;               // only when this is true of the new values ("event == 'Goal'")
  std::string each, id;    // JSON: a list there, every item once; `id` is its running number
  size_t least = 0;        // bytes: shorter ones are something else
};

struct MarkRule {
  Template label;
  Expr high;               // makes a highlight
  std::string kind;        // kill | death | goal | ...
  int64_t back_ms = 0;     // it happened this long ago
  std::vector<std::pair<std::string, Expr>> detail;
  int64_t streak_ms = 0;   // this close after each other they belong together
  std::map<int, std::string> streak;  // the 3rd in a row: "Triple kill"
};

struct Rule {
  int on = -1;             // a read ...
  std::string log;         // ... or a log source
  std::string in;          // a read: the value that has/line look at ("ev.msg")
  std::string has, line;   // the line has this text (quick), and looks like this
  bool any_case = false;
  bool old = false;        // also for lines from before the recording (to remember things, never to mark)
  Expr when;
  std::vector<std::pair<std::string, Expr>> set;
  std::optional<MarkRule> mark;
  int64_t gap_ms = 0;      // not again within this time
  Template sync;           // a moment that everyone in the match shares
  bool sync_unique = false;  // its name is unique in the world, so clocks don't have to agree
};

struct LogTime { std::string re; bool utc = false; bool running = false; };  // running: seconds since the game started, not the time of day

struct Setup {             // something to switch on, in a file of the game. See gl/pack_setup.h.
  nlohmann::json what;
};

// One step of "how to switch it on". `draw` is a small picture of the menu, drawn by the app:
// {"title": "Settings", "tabs": ["Audio", "Telemetry"], "tab": 1, "rows": [["UDP Telemetry", "On", 1]]}; 1: ringed.
struct GuideStep { std::string text, copy, shot; nlohmann::json draw; };

struct Program { std::string exe, title; };  // the title only when the exe says nothing (javaw.exe)

struct Pack2 {
  std::string id, name, tells, note;
  int version = 0, min_build = 0;
  std::vector<Program> runs;
  std::map<std::string, nlohmann::json> from;  // where it comes from: kind, port, file...
  std::string after;                           // its moments come after the match, from this service
  std::map<std::string, LogTime> log_time;
  std::map<std::string, std::string> names;    // what the game calls it -> what we call it
  std::vector<Read> reads;
  std::vector<Rule> rules;
  std::map<std::string, Val> vars;             // what it remembers, and how that starts
  std::vector<std::string> fresh;              // these start again with every match
  Expr playing;                                // in a match, not in the menus
  Template match_id;
  bool split = false;                          // a recording for every match, instead of one for the whole evening
  int clock_on = -1;                           // the game's own clock, the same for everyone in the match
  Expr clock_when, clock_ms;
  Template clock_key;
  bool clock_unique = false;                   // its key is unique in the world
  std::vector<std::pair<std::string, Expr>> stats;
  std::vector<nlohmann::json> setup;
  struct Ask { std::string name, text; };
  std::vector<Ask> ask;                        // what only the player knows (their name in the game)
  std::vector<GuideStep> guide;
  std::string guide_link;
};
// `why` says what's wrong, for whoever writes packs.
std::optional<Pack2> read_pack(const nlohmann::json& j, std::string* why);
std::optional<Pack2> read_pack(std::string_view text, std::string* why);

// A moment that friends' recordings have too.
struct SharedMoment {
  std::string key;
  int64_t rec_ms = 0;
  int64_t unix_s = 0;  // 0: the key is unique in the world
};
// Only a couple of dozen fit. Everyone keeps the ones whose names come first when they're scrambled, so two
// PCs that saw the same things keep the same ones without talking to each other.
// "pk1|minecraft|k3j2h1:4f2.lqx01a;..." Travels as the recording's match key.
std::string pack_match_key(const std::string& pack, const std::string& match_id, const std::vector<SharedMoment>& moments);
struct PackKey {
  std::string pack;
  struct At { std::string key; std::optional<int64_t> rec_ms; int64_t unix_s = 0; };
  std::vector<At> at;
};
std::optional<PackKey> parse_pack_key(const std::string& key);
bool same_pack_match(const PackKey& a, const PackKey& b);
std::optional<int64_t> pack_offset(const PackKey& mine, const PackKey& theirs);

// Turns what the game says into moments. No reading in here, so it's tested with samples.
class Engine : private Values {
 public:
  explicit Engine(Pack2 p, std::map<std::string, std::string> answers = {}, int utc_offset_s = 0);
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // `source` is its name in the pack's "from". rec_ms: where the recording is, unix_ms: this PC's clock.
  void json(const std::string& source, const nlohmann::json& j, int64_t rec_ms, int64_t unix_ms, bool old = false);
  void bytes(const std::string& source, std::span<const uint8_t> b, int64_t rec_ms, int64_t unix_ms);
  void line(const std::string& source, std::string_view text, int64_t rec_ms, int64_t unix_ms, bool old = false);

  std::vector<Marker> take_marks();       // new since the last time
  bool playing() const;                   // true if the pack can't tell
  bool splits() const { return p_.split && p_.playing; }
  bool heard() const { return heard_; }   // anything it knows how to read came in
  std::string match_id() const { return match_id_; }
  std::string match_key() const { return pack_match_key(p_.id, match_id_, shared_); }
  const std::vector<SharedMoment>& shared() const { return shared_; }
  nlohmann::json stats() const;
  const Pack2& pack() const { return p_; }
  Val value(const std::string& name) const { return get(name, false); }  // for tests and the "is it on?" check

 private:
  Val get(const std::string& name, bool before) const override;
  Val most(const std::string& name, double ms, bool high) const override;
  double now() const override { return (double)rec_ms_; }
  std::string called(const std::string& t) const override { const auto it = p_.names.find(t); return it == p_.names.end() ? t : it->second; }
  void sample(size_t read, std::map<std::string, Val> values);
  void run(int read, const std::string& log, std::string_view text, bool old);
  const nlohmann::json* find(const nlohmann::json& j, const std::string& pointer) const;
  void apply(size_t rule, bool old);
  void log_json(const std::string& source, std::string_view text, bool old);
  void look_who_plays();
  void after();
  const std::regex* regex_for(size_t rule);

  Pack2 p_;
  int utc_offset_s_ = 0;
  std::map<std::string, Val> now_, before_, vars_;
  std::vector<std::string> groups_;       // $1, $2 ... of the line that's being read
  std::map<std::string, double> keep_;    // how far back high() and low() look
  std::map<std::string, std::deque<std::pair<int64_t, double>>> past_;
  std::map<size_t, double> last_id_;      // of a list
  struct Pattern { std::string text; std::optional<std::regex> re; };
  std::vector<Pattern> patterns_;
  std::map<std::string, std::regex> times_;
  std::map<std::string, int64_t> zero_;   // running log clocks: this PC's clock when theirs was at 0
  std::vector<int64_t> last_mark_;
  std::map<std::string, std::pair<int, int64_t>> streaks_;  // how many, and when the last one was
  std::vector<Marker> marks_;
  std::vector<SharedMoment> shared_;
  std::string match_id_;
  std::optional<bool> was_playing_;
  int64_t rec_ms_ = 0, unix_ms_ = 0;
  int next_id_ = 1;
  bool heard_ = false, old_ = false;     // old_: what's coming in is from before the recording
};

}  // namespace gl::packs
