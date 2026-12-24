#pragma once
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/util.h"

namespace gl {

enum class MarkerSource { Api, Template, Manual };
const char* to_string(MarkerSource s);
MarkerSource marker_source_from(std::string_view s);

struct Marker {
  std::string id;          // unique in the session, e.g. "lol_42" or "m_0003"
  int64_t time_ms = 0;     // from recording start
  MarkerSource source = MarkerSource::Manual;
  std::string label;       // "Pentakill"
  std::string weight = "normal";  // "high" markers make highlights
  nlohmann::json detail = nlohmann::json::object();
};

struct Highlight {
  int64_t start_ms = 0;
  int64_t end_ms = 0;
  std::vector<std::string> marker_ids;
  std::string label;
  bool kept = true;
  std::string file;        // clip file name once cut, empty until then
};

struct MediaFile {
  std::string name;        // "recording.mkv", "recording.mp4", "recording_part2.mp4"
  int64_t start_ms = 0;    // offset from session start
  int64_t duration_ms = 0;
  int width = 0;
  int height = 0;
};

struct Track {
  int index = 0;
  std::string name;        // "Full mix", "Mic", "Discord", "Game", "Rest of system", "Everything but your mic"
  std::string source;      // "mix" | "mic" | "discord" | "game" | "system" | "speakers"
};

enum class SessionState { Recording, Complete, Recovered };
const char* to_string(SessionState s);

struct Session {
  int schema = 1;
  std::string id;          // folder name, e.g. "2026-12-20_2114_lol"
  std::string game_id;
  std::string game_name;
  std::string started_utc;
  std::string ended_utc;
  SessionState state = SessionState::Recording;
  std::string app_build;   // version_full() of the recorder
  std::string encoder;     // "h264_nvenc"
  std::vector<MediaFile> files;
  std::vector<Track> tracks;
  std::vector<Marker> markers;
  std::vector<Highlight> highlights;
  bool kept = false;
  nlohmann::json extra = nlohmann::json::object();

  int64_t duration_ms() const;
  std::string next_manual_marker_id() const;
  bool has_marker(const std::string& id) const;
  void add_marker(Marker m);  // keeps markers sorted by time, ignores duplicate ids
};

std::vector<Track> default_tracks();  // of a new recording

// Windows records each app on its own clock, so the same sound from two tracks played
// together is a few ms apart and sounds hollow. "Rest of system" is all but the game,
// so Discord is in there too.
bool track_contains(const Session& s, int a, int b);  // everything in track b is in track a as well
bool tracks_overlap(const Session& s, int a, int b);  // some sound is in both
// The tracks the full mix is made of: game, Discord and mic. If the game's own track is
// silent while the speakers weren't (`levels_db`, one per track), the speakers and the mic.
// Empty: leave the recording as it is.
std::vector<int> full_mix_tracks(const Session& s, const std::vector<double>& levels_db);
nlohmann::json session_to_json(const Session& s);
Session session_from_json(const nlohmann::json& j);
bool save_session(const fs::path& file, const Session& s, std::string* err = nullptr);
std::optional<Session> load_session(const fs::path& file);
// Changes a part of the file as it is now, one change at a time: others may have added to it.
bool edit_session(const fs::path& file, const std::function<void(Session&)>& change);

// A session left in Recording state on disk was interrupted (crash, power cut).
bool needs_recovery(const Session& s);

}  // namespace gl
