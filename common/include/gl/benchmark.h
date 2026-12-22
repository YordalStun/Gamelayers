#pragma once
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/config.h"

// The PC test behind "Recommended": records a short made-up match with the
// real recorder parts and picks the best quality this PC handles with room to
// spare for the game. This file only decides; client/src/benchmark.cpp measures.
namespace gl {

// One quality template, measured.
struct BenchStep {
  std::string template_id;   // "dragon"
  int width = 0, height = 0; // what was recorded
  int fps = 0, kbps = 0;
  double max_fps = 0;        // frames per second when going flat out
  bool paced = false;        // the real-time recording ran too
  double missed_pct = 0;     // frames that came too late in the real-time recording
  double cpu_pct = 0;        // share of the whole processor the recording used
  bool file_ok = false;      // the test video opened and had the right length
};

// One way of shrinking old matches, tried on the video the recording test made.
struct ArchiveStep {
  std::string codec;         // "av1" | "vvc" | "hevc", as in Config::archive_codec
  std::string encoder;       // "av1_nvenc", "libsvtav1"; empty if this PC has none
  bool hw_encoder = false;
  double speed = 0;          // 2 = an hour of matches takes half an hour
  bool file_ok = false;      // the small video opened and had the right size
  bool plays = false;        // Windows can show it, so the app's player can too
};

struct BenchResult {
  std::string gpu, encoder;       // "NVIDIA GeForce RTX 4060", "h264_nvenc"
  bool gpu_software = false;      // no usable graphics card
  bool hw_encoder = false;        // the graphics card encodes the video
  bool on_battery = false;
  int screen_w = 0, screen_h = 0, screen_hz = 0;
  int cores = 0;
  double ram_gb = 0;
  double disk_mb_s = 0, disk_free_gb = 0;
  std::vector<BenchStep> steps;   // in the order they were tried
  std::vector<ArchiveStep> archive;
  bool cancelled = false;
  std::string error;              // the test couldn't run at all
  std::string when_utc;

  // Filled in by decide().
  std::string template_id;        // the recommended quality; empty if the test didn't finish
  bool struggles = false;         // even the lowest quality had trouble
  int storage_cap_gb = 100;
  std::string archive_codec;      // for old matches; empty = none was good enough (or none was tested)
  std::string theme;              // "forest", or "low" for low performance mode
};

// Qualities worth testing on this screen, highest first. A quality that only
// adds pixels the screen doesn't have is left out.
std::vector<const QualityTemplate*> bench_candidates(int screen_h);

// Going flat out, a quality must reach this many times its own frame rate:
// a game is using the same PC while it records.
constexpr double kBenchHeadroom = 2.0;
constexpr double kBenchMaxMissedPct = 1.0;
constexpr double kBenchMaxCpuPct = 20.0;
constexpr double kBenchDiskHeadroom = 4.0;

enum class BenchVerdict { Pass, TooSlow, MissedFrames, TooMuchCpu, DiskTooSlow, BadFile, NotFinished };
BenchVerdict judge(const BenchStep& s, double disk_mb_s);
// True when the flat-out part alone rules this quality out, so the real-time part can be skipped.
bool flat_out_fails(const BenchStep& s, double disk_mb_s);

// Shrinking runs overnight, about six hours while nobody is at the PC. At half
// speed that is still three hours of matches a night.
constexpr double kArchiveMinSpeed = 0.5;

enum class ArchiveVerdict { Pass, NoEncoder, BadFile, CantPlay, TooSlow };
ArchiveVerdict judge(const ArchiveStep& s);
const char* codec_name(const std::string& codec);  // "vvc" -> "H.266"

void decide(BenchResult& r);

// Sets the quality, and the format for old matches when one passed. first_setup
// also sets the video format, encoder and storage cap, and turns shrinking off
// when nothing passed; from Settings those stay as the user chose them.
void apply_recommended(Config& c, const BenchResult& r, bool first_setup);

// Plain words for the result screen.
std::string bench_headline(const BenchResult& r);
std::string bench_details(const BenchResult& r);
std::string bench_archive_text(const BenchResult& r);  // empty if it wasn't tested

nlohmann::json bench_to_json(const BenchResult& r);
std::optional<BenchResult> bench_from_json(const nlohmann::json& j);

}  // namespace gl
