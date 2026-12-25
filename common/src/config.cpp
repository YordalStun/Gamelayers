#include "gl/config.h"
#include "gl/log.h"
#include "gl/packs.h"

namespace gl {
using nlohmann::json;

Config Config::defaults() {
  Config c;
  packs::add_missing(c);
  return c;
}

json config_to_json(const Config& c) {
  json j = c.unknown.is_object() ? c.unknown : json::object();
  json games = json::array();
  for (auto& g : c.games) games.push_back({{"id", g.id}, {"name", g.name}, {"process", g.process}, {"enabled", g.enabled}});
  j["recording"] = {{"quality", c.quality}, {"fps", c.fps}, {"bitrate_kbps", c.bitrate_kbps}, {"max_height", c.max_height},
                    {"live_codec", c.live_codec}, {"encoder", c.encoder}, {"games", games},
                    {"record_other_games", c.record_other_games}, {"ignored_processes", c.ignored_processes}};
  j["audio"] = {{"mic_device", c.mic_device}, {"discord_track", c.discord_track}, {"mic_mono", c.mic_mono}, {"aac_kbps", c.aac_kbps}};
  j["storage"] = {{"recordings_dir", c.recordings_dir}, {"archive_dir", c.archive_dir}, {"archive_cap_gb", c.archive_cap_gb},
                  {"cap_gb", c.storage_cap_gb}, {"retention_days", c.retention_days}};
  j["markers"] = {{"hotkey_marker", c.hotkey_marker}, {"hotkey_toggle", c.hotkey_toggle},
                  {"hotkey_library", c.hotkey_library}, {"badge_enabled", c.badge_enabled},
                  {"badge_sound", c.badge_sound}, {"highlight_pre_s", c.highlight_pre_s},
                  {"highlight_post_s", c.highlight_post_s}};
  j["archive"] = {{"codec", c.archive_codec}, {"quality", c.archive_quality},
                  {"window_start", c.archive_window_start}, {"window_end", c.archive_window_end},
                  {"cpu_idle", c.archive_cpu_idle}, {"gpu_idle", c.archive_gpu_idle},
                  {"enabled", c.archive_enabled}};
  j["general"] = {{"start_with_windows", c.start_with_windows}, {"server_url", c.server_url}, {"welcome_done", c.welcome_done}, {"share_games", c.share_games}, {"lan_told", c.lan_told},
                  {"auto_update", c.auto_update}, {"theme", c.theme}, {"theme_picked", c.theme_picked}, {"animations", c.animations}, {"sounds", c.sounds}, {"sound_volume", c.sound_volume}};
  j["clips"] = {{"dir", c.clips_dir}, {"quality", c.clip_quality}, {"format", c.clip_format}};
  j["schema"] = 1;
  return j;
}

template <typename T>
static void get(const json& o, const char* k, T& out) {
  if (!o.is_object() || !o.contains(k)) return;
  try { out = o.at(k).get<T>(); } catch (...) { /* wrong type: keep default */ }
}

Config config_from_json(const json& j) {
  Config c = Config::defaults();
  if (!j.is_object()) return c;
  static const char* known[] = {"recording", "audio", "storage", "markers", "archive", "general", "clips", "schema"};
  c.unknown = json::object();
  for (auto it = j.begin(); it != j.end(); ++it) {
    bool k = false;
    for (auto* n : known) k |= it.key() == n;
    if (!k) c.unknown[it.key()] = it.value();
  }
  json r = j.value("recording", json::object());
  get(r, "quality", c.quality); get(r, "fps", c.fps); get(r, "bitrate_kbps", c.bitrate_kbps);
  // Settings from before templates: keep recording at the game's own size.
  if (j.contains("recording")) c.max_height = 0;
  get(r, "max_height", c.max_height);
  get(r, "live_codec", c.live_codec); get(r, "encoder", c.encoder);
  get(r, "record_other_games", c.record_other_games); get(r, "ignored_processes", c.ignored_processes);
  if (r.contains("games") && r["games"].is_array()) {
    c.games.clear();
    for (auto& g : r["games"]) {
      GameEntry e;
      get(g, "id", e.id); get(g, "name", e.name); get(g, "process", e.process); get(g, "enabled", e.enabled);
      if (!e.id.empty() && !e.process.empty()) c.games.push_back(e);
    }
  }
  packs::add_missing(c);  // settings saved before a pack existed (CS2) still get it
  json a = j.value("audio", json::object());
  get(a, "mic_device", c.mic_device); get(a, "discord_track", c.discord_track); get(a, "aac_kbps", c.aac_kbps);
  get(a, "mic_mono", c.mic_mono);
  json s = j.value("storage", json::object());
  get(s, "recordings_dir", c.recordings_dir); get(s, "archive_dir", c.archive_dir);
  get(s, "archive_cap_gb", c.archive_cap_gb);
  get(s, "cap_gb", c.storage_cap_gb); get(s, "retention_days", c.retention_days);
  json m = j.value("markers", json::object());
  get(m, "hotkey_marker", c.hotkey_marker); get(m, "hotkey_toggle", c.hotkey_toggle);
  get(m, "hotkey_library", c.hotkey_library); get(m, "badge_enabled", c.badge_enabled);
  get(m, "badge_sound", c.badge_sound); get(m, "highlight_pre_s", c.highlight_pre_s);
  get(m, "highlight_post_s", c.highlight_post_s);
  json ar = j.value("archive", json::object());
  get(ar, "codec", c.archive_codec); get(ar, "quality", c.archive_quality);
  get(ar, "window_start", c.archive_window_start); get(ar, "window_end", c.archive_window_end);
  get(ar, "cpu_idle", c.archive_cpu_idle); get(ar, "gpu_idle", c.archive_gpu_idle);
  get(ar, "enabled", c.archive_enabled);
  json g = j.value("general", json::object());
  get(g, "start_with_windows", c.start_with_windows); get(g, "server_url", c.server_url);
  get(g, "welcome_done", c.welcome_done);
  get(g, "share_games", c.share_games); get(g, "lan_told", c.lan_told);
  get(g, "auto_update", c.auto_update);
  get(g, "theme", c.theme); get(g, "theme_picked", c.theme_picked); get(g, "animations", c.animations); get(g, "sounds", c.sounds); get(g, "sound_volume", c.sound_volume);
  c.sound_volume = std::clamp(c.sound_volume, 0, 100);
  json cl = j.value("clips", json::object());
  get(cl, "dir", c.clips_dir); get(cl, "quality", c.clip_quality); get(cl, "format", c.clip_format);

  // Clamp values a hand-edited file could break.
  if (c.fps < 10 || c.fps > 240) c.fps = 60;
  if (c.aac_kbps < 64 || c.aac_kbps > 320) c.aac_kbps = 160;
  if (c.storage_cap_gb < 5) c.storage_cap_gb = 5;
  if (c.archive_cap_gb < 0) c.archive_cap_gb = 0;
  if (c.archive_cap_gb > 0 && c.archive_cap_gb < 5) c.archive_cap_gb = 5;
  if (c.retention_days < 1) c.retention_days = 1;
  // It names a folder: only small letters, numbers and dashes.
  if (c.theme.empty() || c.theme.size() > 60 || c.theme.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != std::string::npos) c.theme = "forest";
  if (c.highlight_pre_s < 0 || c.highlight_pre_s > 600) c.highlight_pre_s = 30;
  if (c.highlight_post_s < 0 || c.highlight_post_s > 600) c.highlight_post_s = 10;
  return c;
}

Config load_config(const fs::path& path) {
  auto text = read_file(path);
  if (!text) return Config::defaults();
  try {
    return config_from_json(json::parse(*text));
  } catch (const std::exception& e) {
    log_warn("config {} is not valid JSON ({}); using defaults", path.string(), e.what());
    return Config::defaults();
  }
}

bool save_config(const fs::path& path, const Config& c) {
  std::string err;
  if (!atomic_write(path, config_to_json(c).dump(2), &err)) {
    log_error("could not save config: {}", err);
    return false;
  }
  return true;
}

const std::vector<QualityTemplate>& quality_templates() {
  static const std::vector<QualityTemplate> t = {
      {"minion", "Minion", 720, 30, 4000},
      {"scuttle", "Scuttle", 1080, 30, 6000},
      {"dragon", "Dragon", 1080, 60, 10000},
      {"baron", "Baron", 1440, 60, 16000},
      {"elder", "Elder Dragon", 0, 60, 24000},
  };
  return t;
}

const QualityTemplate* matching_template(const Config& c) {
  for (auto& t : quality_templates())
    if (c.max_height == t.max_height && c.fps == t.fps && c.bitrate_kbps == t.kbps) return &t;
  return nullptr;
}

void apply_template(Config& c, const QualityTemplate& t) {
  c.max_height = t.max_height;
  c.fps = t.fps;
  c.bitrate_kbps = t.kbps;
}

double gb_per_hour(int kbps) { return kbps * 3600.0 / 8.0 / 1e6; }

void recording_size(int game_w, int game_h, int max_height, int* w, int* h) {
  int ow = game_w, oh = game_h;
  if (max_height > 0 && game_h > max_height && game_h > 0) {
    oh = max_height;
    ow = (int)((int64_t)game_w * max_height / game_h);
  }
  *w = std::max(2, ow & ~1);
  *h = std::max(2, oh & ~1);
}

int auto_bitrate_kbps(const std::string& quality, int w, int h, int fps) {
  // Base: about 0.10 bits per pixel per frame at Balanced (1080p60 ~ 12 Mbps).
  double bpp = quality == "light" ? 0.06 : quality == "high" ? 0.16 : 0.10;
  double kbps = static_cast<double>(w) * h * (fps > 0 ? fps : 60) * bpp / 1000.0;
  if (kbps < 2500) kbps = 2500;
  if (kbps > 80000) kbps = 80000;
  return static_cast<int>(kbps / 500.0 + 0.5) * 500;
}

}  // namespace gl
