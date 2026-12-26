#pragma once
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/util.h"

namespace gl {

struct GameEntry {
  std::string id;        // "lol"
  std::string name;      // "League of Legends"
  std::string process;   // "League of Legends.exe"
  bool enabled = true;
};

struct Config {
  // Recording
  std::string quality = "balanced";  // light | balanced | high
  int fps = 60;                      // new installs start on the Dragon template
  int bitrate_kbps = 10000;          // 0 = automatic from resolution and quality
  int max_height = 1080;             // scale down to this many lines; 0 = match the game
  std::string live_codec = "h264";   // h264 | hevc | av1
  std::string encoder = "auto";      // auto | nvenc | software
  std::vector<GameEntry> games;
  bool record_other_games = true;    // games without a game pack: recorded, markers by hotkey only
  std::vector<std::string> ignored_processes;  // "never record this exe"

  // Audio
  std::string mic_device;            // empty = Windows default
  bool discord_track = true;
  bool mic_mono = false;             // a mono mic heard on one side only: use the side with sound, in both ears
  int aac_kbps = 160;

  // Storage
  std::string recordings_dir;        // empty = %USERPROFILE%\Videos\LobbyTapes\recordings
  std::string archive_dir;           // old matches move here; empty = they stay in the recordings folder
  int archive_cap_gb = 0;            // space for that folder; 0 = it shares the recordings' own limit
  int storage_cap_gb = 100;
  int retention_days = 14;

  // Saved clips: what was chosen the last time
  std::string clips_dir;             // empty = a Clips folder inside the recordings folder
  std::string clip_quality = "high"; // original | high | medium | small
  std::string clip_format = "mp4";   // mp4 | av1 | mkv

  // Markers and highlights
  std::string hotkey_marker = "Ctrl+Alt+M";
  std::string hotkey_toggle = "Ctrl+Alt+R";
  std::string hotkey_library = "Ctrl+Alt+L";
  bool badge_enabled = true;         // decided: on by default
  bool badge_sound = true;           // decided: on by default (covers exclusive fullscreen)
  int highlight_pre_s = 30;
  int highlight_post_s = 10;

  // Archive (compress later)
  std::string archive_codec = "av1"; // av1 | hevc | h264 | vvc
  int archive_quality = 30;
  std::string archive_window_start = "01:00";
  std::string archive_window_end = "07:00";
  int archive_cpu_idle = 25;
  int archive_gpu_idle = 25;
  bool archive_enabled = true;

  // General
  bool start_with_windows = false;
  std::string theme = "forest";      // the folder of a theme, or low: the app's own look, nothing moves
  bool theme_picked = false;         // it was chosen: until then the app asks
  bool animations = true;
  bool sounds = true;                // the theme's sounds and the buttons' tap, only while you use the window
  int sound_volume = 70;             // 0..100
  bool welcome_done = false;         // the first setup was finished or skipped
  int64_t lan_told = 0;              // the LAN party this PC has already said hello to
  bool share_games = true;           // send the crew a 720p copy after each game
  bool auto_update = true;           // get new versions in the background and install them when the app isn't used
  std::string server_url;            // e.g. https://friends.example.net:8443

  nlohmann::json unknown;            // keys we don't know, kept on save

  static Config defaults();
};

// The most that recordings and archive take together.
inline int storage_limit_gb(const Config& c) { return c.storage_cap_gb + (c.archive_dir.empty() ? 0 : c.archive_cap_gb); }

nlohmann::json config_to_json(const Config& c);
Config config_from_json(const nlohmann::json& j);
Config load_config(const fs::path& path);   // missing or broken file -> defaults
bool save_config(const fs::path& path, const Config& c);

// Quality templates: one click sets resolution, frame rate and bit rate.
struct QualityTemplate {
  const char* id;      // "dragon"
  const char* name;    // "Dragon"
  int max_height;      // 0 = match the game
  int fps;
  int kbps;
};
const std::vector<QualityTemplate>& quality_templates();          // lowest to highest
const QualityTemplate* matching_template(const Config& c);        // nullptr = custom
void apply_template(Config& c, const QualityTemplate& t);
double gb_per_hour(int kbps);                                      // video only
// The size to record at: the game's size, scaled down to max_height (even numbers).
void recording_size(int game_w, int game_h, int max_height, int* w, int* h);

// Bitrate the encoder should use when bitrate_kbps == 0.
int auto_bitrate_kbps(const std::string& quality, int width, int height, int fps);

}  // namespace gl
