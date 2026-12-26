#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/util.h"

// The reading and writing around game packs that isn't about sockets: files, streams and layouts.
namespace gl::packs {

// Where a pack's {places} are on this PC: game (the folder its program is in), game1..game3 (that many
// folders up), documents, local, locallow, roaming. A pack can't name any other place.
using Places = std::map<std::string, fs::path>;
Places places_for_game(const fs::path& exe, Places user);
// "{local}/Game/logs/*.txt": starts with a place, no "..", * and ? only for files to read. "" = fine.
std::string wrong_path(const std::string& pattern, bool wildcards);
std::optional<fs::path> place_file(const std::string& pattern, const Places& places);

// The file that matches and was written to last: a game starts a new log now and then.
std::vector<std::pair<fs::path, fs::file_time_type>> matching_files(const std::vector<std::string>& patterns, const Places& places);
std::optional<fs::path> newest_file(const std::vector<std::string>& patterns, const Places& places);

// Follows a log while a game writes it. Never stands in the game's way: it can still rename or delete the file.
class LogTail {
 public:
  LogTail(std::vector<std::string> patterns, Places places) : patterns_(std::move(patterns)), places_(std::move(places)) {}
  // New lines since the last time. What was there already comes first, marked old (only the end of a huge file).
  void poll(const std::function<void(std::string_view line, bool old)>& on_line);
  const fs::path& file() const { return file_; }

 private:
  void take(const std::string& bytes, bool old, const std::function<void(std::string_view, bool)>& on_line);
  std::vector<std::string> patterns_;
  Places places_;
  fs::path file_;
  uint64_t at_ = 0;
  std::string rest_;       // a line that isn't finished yet
  bool wide_ = false;      // UTF-16
  bool started_ = false;   // files that show up later are new, all of them
  int64_t looked_ms_ = 0;  // for a newer file
};

// Cuts a stream of JSON texts, with or without anything between them, into whole ones.
class JsonStream {
 public:
  void feed(std::string_view bytes, const std::function<void(std::string_view json)>& on_json);

 private:
  std::string buf_;
  size_t seen_ = 0;
  int depth_ = 0;
  bool text_ = false, escape_ = false;
};

// iRacing's shared memory describes itself: {"SessionTime": 12.5, "IsOnTrack": true, ...}.
// Nothing while the sim isn't running, or if it was writing just then.
std::optional<nlohmann::json> irsdk_json(std::span<const uint8_t> memory);

// Switching something on in one of the game's files, so the game tells us things:
//   {"kind": "ini", "file", "section", "set": {"Key": "Value"}}
//   {"kind": "xml", "file", "tag": ["udp"], "set": {"enabled": "true"}}   the first of these tags that's there
//   {"kind": "file", "file", "text"}                                      a file of our own ({token} in it)
//   {"kind": "add_on", "name": "truck"}                                   an add-on that comes with the app (places "app"),
//                                                                         for the one game it's made for
//   "if_there": true   only if the file exists already
std::string wrong_setup(const nlohmann::json& s);  // "" = fine
struct SetupResult {
  enum What { Done, Already, NotThere, Failed } what = Failed;
  std::string file, error;
};
// Keeps a copy of a file it changes next to it (.before-lobby-tapes).
SetupResult apply_setup(const nlohmann::json& s, const Places& places, const std::string& token);
// When the pack goes: as it was, unless the file was changed by someone else since.
void undo_setup(const nlohmann::json& s, const Places& places, const std::string& token);

// The two edits, on text.
std::string ini_set(std::string text, const std::string& section, const std::map<std::string, std::string>& set);
std::optional<std::string> xml_set(std::string text, const std::vector<std::string>& tags, const std::map<std::string, std::string>& set);

}  // namespace gl::packs
