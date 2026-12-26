#include "gl/first_setup.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace gl {
namespace {
double tidy(double gb, double most = 1e9) {  // the nearest step people would pick themselves
  const double step = gb < 10 || (most < 100 && gb < 50) ? 1 : gb < 100 ? 5 : gb < 500 ? 10 : gb < 1000 ? 50 : gb < 5000 ? 100 : 500;
  return std::round(gb / step) * step;
}
}  // namespace

std::string root_of(const std::string& p) {
  if (p.size() < 2 || p[1] != ':') return "";
  const char c = p[0] >= 'a' && p[0] <= 'z' ? (char)(p[0] - 32) : p[0];
  return c >= 'A' && c <= 'Z' ? std::string{c, ':', '\\'} : "";
}

std::string archive_drive(const std::vector<DriveInfo>& drives, const std::string& recordings_root) {
  double here = 0;
  for (auto& d : drives) if (d.root == recordings_root) here = d.free_gb;
  const DriveInfo* best = nullptr;
  for (auto& d : drives)
    if (d.fixed && d.root != recordings_root && d.free_gb >= 50 && (!best || d.free_gb > best->free_gb)) best = &d;
  return best && best->free_gb > here * 1.2 ? best->root : "";
}

double slider_pos(double gb, double max_gb) {
  if (max_gb <= kSliderMinGb) return 1;
  return std::clamp(std::log(std::max(gb, kSliderMinGb) / kSliderMinGb) / std::log(max_gb / kSliderMinGb), 0.0, 1.0);
}

int slider_gb(double pos, double max_gb) {
  if (max_gb <= kSliderMinGb) return (int)std::max(1.0, std::floor(max_gb));
  const double gb = kSliderMinGb * std::pow(max_gb / kSliderMinGb, std::clamp(pos, 0.0, 1.0));
  return (int)std::clamp(tidy(gb, max_gb), kSliderMinGb, std::floor(max_gb));
}

int suggested_archive_gb(double free_gb) {
  if (free_gb <= 0) return 300;
  return (int)std::clamp(tidy(free_gb / 2), 5.0, 1000.0);
}

std::string space_text(double gb) {
  if (gb >= 1000) return std::format("{:.1f} TB", std::floor(gb / 100) / 10);
  return std::format("{:.0f} GB", std::floor(gb));
}

double hour_gb(const Config& c) {
  const int kbps = c.bitrate_kbps > 0 ? c.bitrate_kbps : auto_bitrate_kbps(c.quality, 1920, c.max_height > 0 ? c.max_height : 1080, c.fps);
  return gb_per_hour(kbps + 3 * c.aac_kbps);  // the game, your friends, your mic
}

double hour_gb_archived(const Config& c) {
  if (!c.archive_enabled) return hour_gb(c);
  const std::string& k = c.archive_codec;
  return hour_gb(c) * (k == "vvc" ? 0.30 : k == "av1" ? 0.35 : k == "hevc" ? 0.50 : 0.75);
}

std::string hours_text(double gb, double each, bool shrunk) {
  const double h = each > 0 ? gb / each : 0;
  const std::string tail = shrunk ? ", shrunk" : " of games";
  if (h < 1.5) return "about an hour" + tail;
  return std::format("about {:.0f} hours{}", h < 20 ? std::floor(h) : h < 100 ? std::floor(h / 5) * 5 : std::floor(h / 10) * 10, tail);
}

void apply_safe(Config& c, bool good_graphics) {
  for (auto& t : quality_templates())
    if (std::string("scuttle") == t.id) apply_template(c, t);
  c.live_codec = "h264";
  c.encoder = "auto";
  c.archive_enabled = false;  // whether this PC can shrink and play them isn't known without the test
  if (!c.theme_picked) c.theme = good_graphics ? "forest" : "low";
}

std::string archive_takes(double speed) {
  const double m = 60 / std::max(speed, 0.01);
  if (m < 5) return "less than 5 minutes";
  if (m < 57.5) return std::format("about {:.0f} minutes", m < 20 ? std::round(m) : std::round(m / 5) * 5);
  return m < 75 ? "about an hour" : m < 105 ? "about an hour and a half" : "about two hours";
}

std::string archive_note(const BenchResult& r) {
  // The best one that didn't make it, in one short line.
  for (const char* codec : {"vvc", "av1", "hevc"})
    for (auto& a : r.archive) {
      if (a.codec != codec || a.codec == r.archive_codec) continue;
      const char* n = codec_name(a.codec);
      switch (judge(a)) {
        case ArchiveVerdict::TooSlow: return std::format("{} works, but is too slow here", n);
        case ArchiveVerdict::CantPlay: return std::format("Windows can't play {} here", n);
        case ArchiveVerdict::NoEncoder: return std::format("This PC can't make {}", n);
        case ArchiveVerdict::BadFile: return std::format("{} didn't work here", n);
        default: break;
      }
    }
  return "";
}

std::string username_from(const std::string& name, int again) {
  std::string out;
  for (size_t i = 0; i < name.size(); ++i) {
    const char c = name[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    else if (c >= 'A' && c <= 'Z') out += (char)(c + 32);
    else if (c == '\xC3' && i + 1 < name.size()) {  // the letters with accents most names have
      static const char* plain = "aaaaaaaceeeeiiiidnooooo.ouuuuypsaaaaaaaceeeeiiiidnooooo.ouuuuypy";
      const auto d = static_cast<unsigned char>(name[++i]);
      if (d >= 0x80 && d <= 0xBF && plain[d - 0x80] != '.') out += plain[d - 0x80];
    }
  }
  if (out.size() < 2) out = out.empty() ? "player" : "player" + out;
  if (out.size() > 24) out.resize(24);
  if (again > 0) out += std::to_string(again + 1);
  return out;
}

}  // namespace gl
