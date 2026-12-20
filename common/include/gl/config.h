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
  int fps = 60;
  int bitrate_kbps = 0;              // 0 = automatic from resolution and preset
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
  std::string recordings_dir;        // empty = %USERPROFILE%\Videos\GameLayers\recordings
  std::string archive_dir;
  int storage_cap_gb = 100;
  int retention_days = 14;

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
  bool welcome_done = false;         // the first-run walkthrough was finished or skipped
  std::string server_url;            // e.g. https://friends.example.net:8443

  nlohmann::json unknown;            // keys we don't know, kept on save

  static Config defaults();
};

nlohmann::json config_to_json(const Config& c);
Config config_from_json(const nlohmann::json& j);
Config load_config(const fs::path& path);   // missing or broken file -> defaults
bool save_config(const fs::path& path, const Config& c);

// Bitrate the encoder should use when bitrate_kbps == 0.
int auto_bitrate_kbps(const std::string& quality, int width, int height, int fps);

}  // namespace gl
