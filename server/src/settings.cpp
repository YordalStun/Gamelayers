#include "settings.h"
#include <format>
#include "gl/invite.h"
#include "gl/schedule.h"
#include "server.h"

namespace gl::server {
using nlohmann::json;

namespace {
std::string hhmm(int m) { return std::format("{:02}:{:02}", m / 60, m % 60); }
}

int minutes_of_day(int64_t unix_ms, int off) {
  const int64_t m = unix_ms / 60000 + off;
  return static_cast<int>(((m % 1440) + 1440) % 1440);
}

std::string EncodeTarget::label() const {
  std::string s = codec == "hevc" ? "H.265" : codec == "av1" ? "AV1" : "H.264";
  if (height) s += std::format(", {}p", height);
  if (fps) s += std::format(", {} fps", fps);
  s += kbps ? std::format(", {:.1f} Mbps", kbps / 1000.0) : ", " + quality;
  return s;
}

RunSettings RunSettings::from_options(const Options& o) {
  RunSettings s;
  s.media_cap = o.media_cap_bytes;
  s.full_reserve = o.full_reserve_bytes;
  s.member_cap = o.default_weekly_cap;
  s.retention_days = o.retention_days;
  s.max_members = o.max_members;
  return s;
}

json RunSettings::to_json() const {
  auto gb = [](int64_t b) { return static_cast<double>(b) / static_cast<double>(GB); };
  return {{"public_address", public_address},
          {"media_cap_gb", gb(media_cap)}, {"full_reserve_gb", gb(full_reserve)}, {"member_cap_gb", gb(member_cap)},
          {"retention_days", retention_days}, {"max_members", max_members},
          {"in_mbps", in_mbps}, {"out_mbps", out_mbps},
          {"encode_on", encode_on}, {"encode_start", hhmm(encode_start)}, {"encode_end", hhmm(encode_end)},
          {"encode_wait_games", encode_wait_games},
          {"encode_codec", target.codec}, {"encode_height", target.height}, {"encode_fps", target.fps},
          {"encode_quality", target.quality}, {"encode_kbps", target.kbps},
          {"lan_mode", lan_mode}, {"lan_since_ms", lan_since_ms},
          {"auto_update", auto_update}, {"utc_offset_min", utc_offset_min}};
}

std::string setting_label(const std::string& k, const RunSettings& s) {
  auto gb = [](int64_t b) { return std::format("{:.3g} GB", static_cast<double>(b) / static_cast<double>(GB)); };
  auto speed = [](double m) { return m > 0 ? std::format("{:.4g} Mb/s", m) : std::string("no limit"); };
  auto on = [](bool b) { return std::string(b ? "on" : "off"); };
  const auto& t = s.target;
  if (k == "public_address") return "changed the address to " + (s.public_address.empty() ? "the one from setup" : s.public_address);
  if (k == "media_cap_gb") return "changed the room for shared videos to " + gb(s.media_cap);
  if (k == "full_reserve_gb") return "changed the room for full-quality clips to " + gb(s.full_reserve);
  if (k == "member_cap_gb") return "changed each friend's share to " + gb(s.member_cap);
  if (k == "retention_days") return std::format("changed how long videos are kept to {} day{}", s.retention_days, s.retention_days == 1 ? "" : "s");
  if (k == "max_members") return std::format("changed the places in the crew to {}", s.max_members);
  if (k == "in_mbps") return "changed the speed limit for sending to " + speed(s.in_mbps);
  if (k == "out_mbps") return "changed the speed limit for downloading to " + speed(s.out_mbps);
  if (k == "lan_mode") return "switched LAN Mode " + on(s.lan_mode);
  if (k == "auto_update") return "switched the server updating by itself " + on(s.auto_update);
  if (k == "encode_on") return "switched making games smaller " + on(s.encode_on);
  if (k == "encode_start") return "changed the start of the quiet hours to " + hhmm(s.encode_start);
  if (k == "encode_end") return "changed the end of the quiet hours to " + hhmm(s.encode_end);
  if (k == "encode_wait_games") return "switched waiting while someone plays " + on(s.encode_wait_games);
  if (k == "encode_codec") return std::string("changed the video format to ") + (t.codec == "hevc" ? "H.265" : t.codec == "av1" ? "AV1" : "H.264");
  if (k == "encode_height") return "changed the picture size to " + (t.height ? std::format("{}p", t.height) : "the original");
  if (k == "encode_fps") return "changed the frames per second to " + (t.fps ? std::to_string(t.fps) : "the original");
  if (k == "encode_quality") return "changed the video quality to " + t.quality;
  if (k == "encode_kbps") return "changed the video bitrate to " + (t.kbps ? std::format("{:.3g} Mb/s", t.kbps / 1000.0) : "automatic");
  return {};  // not a setting of ours
}

bool RunSettings::apply(const json& j, std::string* err) {
  RunSettings n = *this;
  std::string bad;
  auto num = [&](const char* key, double lo, double hi, const char* what, auto&& set) {
    auto it = j.find(key);
    if (it == j.end() || !bad.empty()) return;
    if (!it->is_number() || it->template get<double>() < lo || it->template get<double>() > hi) bad = std::format("{} must be {:g} to {:g}", what, lo, hi);
    else set(it->template get<double>());
  };
  auto flag = [&](const char* key, bool& v) {
    if (auto it = j.find(key); it != j.end() && it->is_boolean()) v = it->get<bool>();
  };
  auto time = [&](const char* key, int& v) {
    auto it = j.find(key);
    if (it == j.end() || !bad.empty()) return;
    auto m = it->is_string() ? parse_hhmm(it->get<std::string>()) : std::nullopt;
    if (!m) bad = "times are written like 01:30";
    else v = *m;
  };
  auto bytes = [](double g) { return static_cast<int64_t>(g * static_cast<double>(GB)); };
  if (!j.is_object()) { if (err) *err = "bad request"; return false; }
  if (auto it = j.find("public_address"); it != j.end() && it->is_string()) {
    const std::string t = it->get<std::string>();
    if (t.empty()) n.public_address.clear();
    else if (auto a = parse_address(t)) n.public_address = format_address(*a);
    else bad = "that address doesn't look right. Use a name or number like friends.example.net or 203.0.113.7";
  }
  num("media_cap_gb", 1, 100000, "space for shared videos (GB)", [&](double v) { n.media_cap = bytes(v); });
  num("full_reserve_gb", 0, 100000, "space for full-quality clips (GB)", [&](double v) { n.full_reserve = bytes(v); });
  num("member_cap_gb", 0.1, 100000, "each friend's share (GB)", [&](double v) { n.member_cap = bytes(v); });
  num("retention_days", 1, 365, "days to keep videos", [&](double v) { n.retention_days = static_cast<int>(v); });
  num("max_members", 1, 50, "crew size", [&](double v) { n.max_members = static_cast<int>(v); });
  num("in_mbps", 0, 100000, "speed limit (Mbps)", [&](double v) { n.in_mbps = v; });
  num("out_mbps", 0, 100000, "speed limit (Mbps)", [&](double v) { n.out_mbps = v; });
  num("encode_height", 0, 4320, "picture height", [&](double v) { n.target.height = static_cast<int>(v) / 2 * 2; });
  num("encode_fps", 0, 240, "frames per second", [&](double v) { n.target.fps = static_cast<int>(v); });
  num("encode_kbps", 0, 100000, "video bitrate (kbps)", [&](double v) { n.target.kbps = static_cast<int>(v); });
  num("utc_offset_min", -14 * 60, 14 * 60, "clock offset", [&](double v) { n.utc_offset_min = static_cast<int>(v); });
  flag("lan_mode", n.lan_mode);
  num("lan_since_ms", 0, 9e15, "time", [&](double v) { n.lan_since_ms = static_cast<int64_t>(v); });
  flag("auto_update", n.auto_update);
  flag("encode_on", n.encode_on);
  flag("encode_wait_games", n.encode_wait_games);
  time("encode_start", n.encode_start);
  time("encode_end", n.encode_end);
  if (auto it = j.find("encode_codec"); it != j.end()) {
    const std::string c = it->is_string() ? it->get<std::string>() : "";
    if (c != "h264" && c != "hevc" && c != "av1") bad = "pick H.264, H.265 or AV1";
    else n.target.codec = c;
  }
  if (auto it = j.find("encode_quality"); it != j.end()) {
    const std::string q = it->is_string() ? it->get<std::string>() : "";
    if (q != "small" && q != "balanced" && q != "high") bad = "pick small, balanced or high quality";
    else n.target.quality = q;
  }
  if (bad.empty() && n.full_reserve >= n.media_cap) bad = "leave some space for shared games: full-quality clips can't use all of it";
  if (!bad.empty()) { if (err) *err = bad; return false; }
  *this = n;
  return true;
}

}  // namespace gl::server
