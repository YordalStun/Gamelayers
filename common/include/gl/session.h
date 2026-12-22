#pragma once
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
  std::string name;        // "Full mix", "Mic", "Discord", "Game", "Rest of system"
  std::string source;      // "mix" | "mic" | "discord" | "game" | "system"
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

std::vector<Track> default_tracks();
nlohmann::json session_to_json(const Session& s);
Session session_from_json(const nlohmann::json& j);
bool save_session(const fs::path& file, const Session& s, std::string* err = nullptr);
std::optional<Session> load_session(const fs::path& file);

// A session left in Recording state on disk was interrupted (crash, power cut).
bool needs_recovery(const Session& s);

}  // namespace gl
