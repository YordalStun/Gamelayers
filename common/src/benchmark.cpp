#include "gl/benchmark.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace gl {
using nlohmann::json;

namespace {

const QualityTemplate* find_template(const std::string& id) {
  for (auto& t : quality_templates())
    if (id == t.id) return &t;
  return nullptr;
}

std::string size_text(const BenchStep& s) { return std::format("{}p at {} fps", s.height, s.fps); }

const char* why_not(BenchVerdict v) {
  switch (v) {
    case BenchVerdict::TooSlow: return "left too little room for a game";
    case BenchVerdict::MissedFrames: return "missed frames";
    case BenchVerdict::TooMuchCpu: return "used too much of the processor";
    case BenchVerdict::DiskTooSlow: return "was too much for the drive";
    case BenchVerdict::BadFile: return "didn't save a proper video";
    default: return "";
  }
}

}  // namespace

std::vector<const QualityTemplate*> bench_candidates(int screen_h) {
  // The smallest template that covers the whole screen; "match the game" (0) covers anything.
  int cover = 0;
  for (auto& t : quality_templates())
    if (t.max_height >= screen_h && t.max_height > 0 && (cover == 0 || t.max_height < cover)) cover = t.max_height;
  std::vector<const QualityTemplate*> out;
  for (auto& t : quality_templates())
    if (cover == 0 || (t.max_height > 0 && t.max_height <= cover)) out.push_back(&t);
  std::reverse(out.begin(), out.end());
  return out;
}

bool flat_out_fails(const BenchStep& s, double disk_mb_s) {
  return s.max_fps < s.fps * kBenchHeadroom || disk_mb_s < s.kbps / 8000.0 * kBenchDiskHeadroom;
}

BenchVerdict judge(const BenchStep& s, double disk_mb_s) {
  if (s.max_fps < s.fps * kBenchHeadroom) return BenchVerdict::TooSlow;
  if (disk_mb_s < s.kbps / 8000.0 * kBenchDiskHeadroom) return BenchVerdict::DiskTooSlow;
  if (!s.paced) return BenchVerdict::NotFinished;
  if (!s.file_ok) return BenchVerdict::BadFile;
  if (s.missed_pct > kBenchMaxMissedPct) return BenchVerdict::MissedFrames;
  if (s.cpu_pct > kBenchMaxCpuPct) return BenchVerdict::TooMuchCpu;
  return BenchVerdict::Pass;
}

ArchiveVerdict judge(const ArchiveStep& s) {
  if (s.encoder.empty()) return ArchiveVerdict::NoEncoder;
  if (!s.file_ok) return ArchiveVerdict::BadFile;
  if (!s.plays) return ArchiveVerdict::CantPlay;
  if (s.speed < kArchiveMinSpeed) return ArchiveVerdict::TooSlow;
  return ArchiveVerdict::Pass;
}

const char* codec_name(const std::string& c) {
  return c == "vvc" ? "H.266" : c == "av1" ? "AV1" : c == "hevc" ? "H.265" : c == "h264" ? "H.264" : "?";
}

void decide(BenchResult& r) {
  r.template_id.clear();
  r.archive_codec.clear();
  r.struggles = false;
  r.theme.clear();
  if (r.cancelled || !r.error.empty() || r.steps.empty()) return;

  // The best quality that passed; quality_templates() runs from lowest to highest.
  const auto& all = quality_templates();
  int best = -1;
  for (auto& s : r.steps) {
    if (judge(s, r.disk_mb_s) != BenchVerdict::Pass) continue;
    for (int i = 0; i < (int)all.size(); ++i)
      if (s.template_id == all[i].id) best = std::max(best, i);
  }
  r.struggles = best < 0;
  r.template_id = all[std::max(best, 0)].id;

  // Smallest files first.
  for (const char* codec : {"vvc", "av1", "hevc"})
    for (auto& a : r.archive)
      if (r.archive_codec.empty() && a.codec == codec && judge(a) == ArchiveVerdict::Pass) r.archive_codec = codec;

  // Leave at least half of what's free now for everything else on the drive.
  r.storage_cap_gb = r.disk_free_gb > 0 ? std::clamp((int)(r.disk_free_gb / 2), 5, 100) : 100;

  // Moving backgrounds need a real graphics card and some memory to spare.
  const bool strong = !r.gpu_software && r.hw_encoder && r.ram_gb >= 7.5 && best >= 2;  // Dragon or better
  const bool small_screen = !r.gpu_software && r.hw_encoder && r.ram_gb >= 7.5 && best >= 0 &&
                            r.template_id == bench_candidates(r.screen_h).front()->id;
  r.theme = strong || small_screen ? "forest" : "low";
}

void apply_recommended(Config& c, const BenchResult& r, bool first_setup) {
  const QualityTemplate* t = find_template(r.template_id);
  if (!t) return;
  apply_template(c, *t);
  if (!r.archive_codec.empty()) c.archive_codec = r.archive_codec;
  if (!first_setup) return;
  if (!r.archive.empty()) c.archive_enabled = !r.archive_codec.empty();
  c.live_codec = "h264";  // plays everywhere, and it's what was tested
  c.encoder = "auto";
  c.storage_cap_gb = r.storage_cap_gb;
}

std::string bench_headline(const BenchResult& r) {
  if (r.cancelled) return "Test stopped";
  const QualityTemplate* t = find_template(r.template_id);
  if (!t) return "The test couldn't run on this PC";
  if (r.struggles) return std::format("{} is the safest choice for this PC", t->name);
  return std::format("{} is the best fit for this PC", t->name);
}

std::string bench_details(const BenchResult& r) {
  if (r.cancelled) return "Nothing was changed.";
  if (r.template_id.empty()) return r.error.empty() ? "Nothing was changed." : r.error + ". Nothing was changed.";
  std::string out;
  const BenchStep* won = nullptr;
  for (auto& s : r.steps)
    if (s.template_id == r.template_id) won = &s;
  if (r.struggles) {
    out = "Recording had trouble at every quality, so matches may stutter. ";
    if (!r.hw_encoder) out += "This PC has no graphics card that can record video, so the processor does all the work. ";
  } else if (won) {
    const double spare = won->fps > 0 ? won->max_fps / won->fps : 0;
    out = std::format("It recorded {} {}, and could go {} times faster than it needs to. ", size_text(*won),
                      won->missed_pct < 0.05 ? std::string("without missing a frame")
                                             : std::format("and missed {:.1f}% of frames", won->missed_pct),
                      spare >= 10 ? std::string("more than 10") : std::format("{:.0f}", std::floor(spare)));
  }
  for (auto& s : r.steps) {
    const auto v = judge(s, r.disk_mb_s);
    const QualityTemplate* t = find_template(s.template_id);
    if (!t || s.template_id == r.template_id || v == BenchVerdict::Pass || v == BenchVerdict::NotFinished) continue;
    if (!r.struggles) out += std::format("{} {}. ", t->name, why_not(v));
  }
  if (r.on_battery) out += "This PC is on battery. Plug it in and test again for a fairer result. ";
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::string bench_archive_text(const BenchResult& r) {
  if (r.template_id.empty() || r.archive.empty()) return "";
  auto takes = [](double v) {  // for an hour of matches
    const double m = 60 / std::max(v, 0.01);
    return m < 5 ? std::string("less than 5 minutes") : m < 57.5 ? std::format("about {:.0f} minutes", m < 20 ? std::round(m) : std::round(m / 5) * 5)
         : m < 75 ? std::string("about an hour") : m < 105 ? std::string("about an hour and a half") : std::string("about two hours");
  };
  std::string out;
  bool needs_av1_addon = false;  // the PC does it well, only the player is missing
  for (auto& a : r.archive)
    if (a.codec == r.archive_codec) out = std::format("Old matches shrink to {}. An hour takes {}. ", codec_name(a.codec), takes(a.speed));
    else if (a.codec == "av1" && a.file_ok && a.speed >= kArchiveMinSpeed && !a.plays) needs_av1_addon = true;
  if (out.empty())
    out = needs_av1_addon ? "Old matches stay as they were recorded for now. This PC can shrink them to AV1 once Microsoft's free AV1 Video Extension is installed. "
                          : "Old matches stay as they were recorded, because this PC can't shrink them well. ";
  for (auto& a : r.archive) {
    if (a.codec == r.archive_codec) continue;
    switch (judge(a)) {
      case ArchiveVerdict::TooSlow: out += std::format("{} is too slow here. ", codec_name(a.codec)); break;
      case ArchiveVerdict::CantPlay:
        if (a.codec != "av1") out += std::format("Windows can't play {} on this PC. ", codec_name(a.codec));
        else if (!r.archive_codec.empty()) out += "AV1 needs Microsoft's free AV1 Video Extension to play. ";
        else if (!needs_av1_addon) out += "Windows can't play AV1 on this PC. ";
        break;
      case ArchiveVerdict::BadFile: out += std::format("{} didn't make a proper video. ", codec_name(a.codec)); break;
      case ArchiveVerdict::NoEncoder: out += std::format("This PC can't make {}. ", codec_name(a.codec)); break;
      default: break;
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

json bench_to_json(const BenchResult& r) {
  json archive = json::array();
  for (auto& a : r.archive)
    archive.push_back({{"codec", a.codec}, {"encoder", a.encoder}, {"hw_encoder", a.hw_encoder}, {"speed", a.speed},
                       {"file_ok", a.file_ok}, {"plays", a.plays}});
  json steps = json::array();
  for (auto& s : r.steps)
    steps.push_back({{"template", s.template_id}, {"width", s.width}, {"height", s.height}, {"fps", s.fps}, {"kbps", s.kbps},
                     {"max_fps", s.max_fps}, {"paced", s.paced}, {"missed_pct", s.missed_pct}, {"cpu_pct", s.cpu_pct},
                     {"file_ok", s.file_ok}});
  return {{"schema", 1}, {"when", r.when_utc}, {"gpu", r.gpu}, {"encoder", r.encoder}, {"gpu_software", r.gpu_software},
          {"hw_encoder", r.hw_encoder}, {"on_battery", r.on_battery},
          {"screen", {{"w", r.screen_w}, {"h", r.screen_h}, {"hz", r.screen_hz}}}, {"cores", r.cores}, {"ram_gb", r.ram_gb},
          {"disk_mb_s", r.disk_mb_s}, {"disk_free_gb", r.disk_free_gb}, {"steps", steps}, {"archive", archive}};
}

std::optional<BenchResult> bench_from_json(const json& j) {
  if (!j.is_object() || !j.contains("steps") || !j["steps"].is_array()) return std::nullopt;
  try {
    BenchResult r;
    r.when_utc = j.value("when", "");
    r.gpu = j.value("gpu", "");
    r.encoder = j.value("encoder", "");
    r.gpu_software = j.value("gpu_software", false);
    r.hw_encoder = j.value("hw_encoder", false);
    r.on_battery = j.value("on_battery", false);
    const json sc = j.value("screen", json::object());
    r.screen_w = sc.value("w", 0);
    r.screen_h = sc.value("h", 0);
    r.screen_hz = sc.value("hz", 0);
    r.cores = j.value("cores", 0);
    r.ram_gb = j.value("ram_gb", 0.0);
    r.disk_mb_s = j.value("disk_mb_s", 0.0);
    r.disk_free_gb = j.value("disk_free_gb", 0.0);
    for (auto& s : j["steps"]) {
      BenchStep b;
      b.template_id = s.value("template", "");
      b.width = s.value("width", 0);
      b.height = s.value("height", 0);
      b.fps = s.value("fps", 0);
      b.kbps = s.value("kbps", 0);
      b.max_fps = s.value("max_fps", 0.0);
      b.paced = s.value("paced", false);
      b.missed_pct = s.value("missed_pct", 0.0);
      b.cpu_pct = s.value("cpu_pct", 0.0);
      b.file_ok = s.value("file_ok", false);
      r.steps.push_back(b);
    }
    for (auto& a : j.value("archive", json::array()))
      r.archive.push_back({a.value("codec", ""), a.value("encoder", ""), a.value("hw_encoder", false), a.value("speed", 0.0),
                           a.value("file_ok", false), a.value("plays", false)});
    decide(r);  // the rules may have changed since it was saved
    return r;
  } catch (...) {
    return std::nullopt;  // a hand-edited or older file: test again
  }
}

}  // namespace gl
