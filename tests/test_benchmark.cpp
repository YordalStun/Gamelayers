#include "testing.h"
#include "gl/benchmark.h"

using namespace gl;

namespace {
std::string ids(int h) {
  std::string s;
  for (auto* t : bench_candidates(h)) s += std::string(s.empty() ? "" : ",") + t->id;
  return s;
}
BenchStep step(const char* id, double max_fps, bool paced = true, double missed = 0, double cpu = 3) {
  for (auto& t : quality_templates())
    if (std::string(id) == t.id) {
      BenchStep s;
      s.template_id = id;
      s.height = t.max_height ? t.max_height : 2160;
      s.width = s.height * 16 / 9;
      s.fps = t.fps;
      s.kbps = t.kbps;
      s.max_fps = max_fps;
      s.paced = paced;
      s.missed_pct = missed;
      s.cpu_pct = cpu;
      s.file_ok = paced;
      return s;
    }
  return {};
}
BenchResult pc(int screen_h, std::vector<BenchStep> steps) {
  BenchResult r;
  r.gpu = "NVIDIA GeForce RTX 4060";
  r.encoder = "h264_nvenc";
  r.hw_encoder = true;
  r.screen_h = screen_h;
  r.screen_w = screen_h * 16 / 9;
  r.cores = 12;
  r.ram_gb = 16;
  r.disk_mb_s = 400;
  r.disk_free_gb = 500;
  r.steps = std::move(steps);
  decide(r);
  return r;
}
}  // namespace

TEST("benchmark: only qualities the screen can use are tested, highest first") {
  CHECK_EQ(ids(1080), std::string("dragon,scuttle,minion"));
  CHECK_EQ(ids(1200), std::string("baron,dragon,scuttle,minion"));  // 16:10 laptops
  CHECK_EQ(ids(1440), std::string("baron,dragon,scuttle,minion"));
  CHECK_EQ(ids(2160), std::string("elder,baron,dragon,scuttle,minion"));
  CHECK_EQ(ids(768), std::string("dragon,scuttle,minion"));
  CHECK_EQ(ids(720), std::string("minion"));
  CHECK(!bench_candidates(0).empty());
}

TEST("benchmark: a good PC gets the top quality for its screen and Forest") {
  auto r = pc(1440, {step("baron", 300)});
  CHECK_EQ(r.template_id, std::string("baron"));
  CHECK_EQ(r.theme, std::string("forest"));
  CHECK(!r.struggles);
  CHECK_EQ(r.storage_cap_gb, 100);
  CHECK_EQ(bench_headline(r), std::string("Baron is the best fit for this PC"));
  CHECK_EQ(bench_details(r), std::string("It recorded 1440p at 60 fps without missing a frame, and could go 5 times faster than it needs to."));
}

TEST("benchmark: it steps down when there is no room left for the game") {
  auto r = pc(1440, {step("baron", 90, false), step("dragon", 170)});  // 90 fps is under 2 x 60
  CHECK(flat_out_fails(r.steps[0], r.disk_mb_s));
  CHECK_EQ(r.template_id, std::string("dragon"));
  CHECK(bench_details(r).find("Baron left too little room for a game.") != std::string::npos);
}

TEST("benchmark: missed frames, processor use, drive speed and a bad file all count") {
  CHECK(judge(step("dragon", 200, true, 0.9), 400) == BenchVerdict::Pass);
  CHECK(judge(step("dragon", 200, true, 1.5), 400) == BenchVerdict::MissedFrames);
  CHECK(judge(step("dragon", 200, true, 0, 35), 400) == BenchVerdict::TooMuchCpu);
  CHECK(judge(step("dragon", 200), 4) == BenchVerdict::DiskTooSlow);  // 10 Mbps needs 5 MB/s
  CHECK(judge(step("dragon", 200, false), 400) == BenchVerdict::NotFinished);
  auto bad = step("dragon", 200);
  bad.file_ok = false;
  CHECK(judge(bad, 400) == BenchVerdict::BadFile);
}

TEST("benchmark: a weak PC gets the lowest quality, an honest note and low performance mode") {
  auto r = pc(1080, {step("dragon", 40, false), step("scuttle", 40, false), step("minion", 45, false)});
  CHECK(r.struggles);
  CHECK_EQ(r.template_id, std::string("minion"));
  CHECK_EQ(r.theme, std::string("low"));
  CHECK_EQ(bench_headline(r), std::string("Minion is the safest choice for this PC"));
  CHECK(bench_details(r).find("may stutter") != std::string::npos);
}

TEST("benchmark: Forest needs a real graphics card and enough memory") {
  auto r = pc(1080, {step("dragon", 400)});
  CHECK_EQ(r.theme, std::string("forest"));
  r.ram_gb = 4; decide(r);
  CHECK_EQ(r.theme, std::string("low"));
  r.ram_gb = 16; r.hw_encoder = false; decide(r);
  CHECK_EQ(r.theme, std::string("low"));
  CHECK_EQ(r.template_id, std::string("dragon"));  // the recording itself was fine
  CHECK_EQ(pc(720, {step("minion", 400)}).theme, std::string("forest"));  // top quality for a small screen
}

TEST("benchmark: the storage cap never takes more than half of what's free") {
  auto r = pc(1080, {step("dragon", 400)});
  r.disk_free_gb = 80; decide(r);
  CHECK_EQ(r.storage_cap_gb, 40);
  r.disk_free_gb = 6; decide(r);
  CHECK_EQ(r.storage_cap_gb, 5);
}

TEST("benchmark: applying it changes recording settings only") {
  Config c = Config::defaults();
  c.live_codec = "av1";
  c.hotkey_marker = "Ctrl+F9";
  c.badge_enabled = false;
  auto r = pc(1440, {step("baron", 300)});
  r.disk_free_gb = 120; decide(r);
  apply_recommended(c, r, true);
  CHECK_EQ(c.max_height, 1440);
  CHECK_EQ(c.fps, 60);
  CHECK_EQ(c.bitrate_kbps, 16000);
  CHECK_EQ(c.live_codec, std::string("h264"));
  CHECK_EQ(c.storage_cap_gb, 60);
  CHECK_EQ(c.hotkey_marker, std::string("Ctrl+F9"));
  CHECK(!c.badge_enabled);
}

TEST("benchmark: from Settings it changes the quality and leaves the rest alone") {
  Config c = Config::defaults();
  c.live_codec = "av1";
  c.storage_cap_gb = 250;
  apply_recommended(c, pc(1440, {step("baron", 300)}), false);
  CHECK_EQ(std::string(matching_template(c)->id), std::string("baron"));
  CHECK_EQ(c.live_codec, std::string("av1"));
  CHECK_EQ(c.storage_cap_gb, 250);
}

TEST("benchmark: a stopped or failed test changes nothing") {
  Config c = Config::defaults();
  const auto before = config_to_json(c).dump();
  auto r = pc(1440, {step("baron", 300)});
  r.cancelled = true; decide(r);
  CHECK(r.template_id.empty());
  apply_recommended(c, r, true);
  r.cancelled = false; r.error = "No working video encoder"; decide(r);
  apply_recommended(c, r, true);
  CHECK_EQ(config_to_json(c).dump(), before);
  CHECK_EQ(bench_details(r), std::string("No working video encoder. Nothing was changed."));
}

TEST("benchmark: saves and loads, and a broken file is ignored") {
  auto r = pc(1440, {step("baron", 90, false), step("dragon", 170, true, 0.4, 6)});
  r.on_battery = true;
  auto back = bench_from_json(bench_to_json(r));
  CHECK(back.has_value());
  CHECK_EQ(back->template_id, r.template_id);
  CHECK_EQ(bench_details(*back), bench_details(r));
  CHECK(bench_details(r).find("on battery") != std::string::npos);
  CHECK(!bench_from_json(nlohmann::json()).has_value());
  CHECK(!bench_from_json({{"steps", {{{"fps", "sixty"}}}}}).has_value());
}

namespace {
ArchiveStep arch(const char* codec, double speed, bool plays = true, bool file_ok = true, bool hw = false) {
  return {codec, std::string("lib") + codec, hw, speed, file_ok, plays};
}
BenchResult pc_with(std::vector<ArchiveStep> a) {
  auto r = pc(1080, {step("dragon", 400)});
  r.archive = std::move(a);
  decide(r);
  return r;
}
}  // namespace

TEST("benchmark: old matches get the smallest format that is quick enough and plays back") {
  CHECK_EQ(pc_with({arch("av1", 8), arch("vvc", 0.2)}).archive_codec, std::string("av1"));
  CHECK_EQ(pc_with({arch("av1", 8), arch("vvc", 0.6)}).archive_codec, std::string("vvc"));
  CHECK_EQ(pc_with({arch("av1", 8), arch("vvc", 3, false)}).archive_codec, std::string("av1"));  // Windows can't show it
  CHECK_EQ(pc_with({arch("av1", 8, false), arch("vvc", 3, false), arch("hevc", 9)}).archive_codec, std::string("hevc"));
  CHECK_EQ(pc_with({arch("av1", 8, true, false)}).archive_codec, std::string(""));               // a bad video never wins
  CHECK_EQ(pc_with({}).archive_codec, std::string(""));
}

TEST("benchmark: the archive result is said in plain words") {
  CHECK_EQ(bench_archive_text(pc_with({arch("av1", 8.3), arch("vvc", 0.2)})),
           std::string("Old matches shrink to AV1. An hour takes about 7 minutes. H.266 is too slow here."));
  CHECK_EQ(bench_archive_text(pc_with({arch("av1", 0.7), arch("vvc", 0.1, false)})),
           std::string("Old matches shrink to AV1. An hour takes about an hour and a half. Windows can't play H.266 on this PC."));
  CHECK_EQ(bench_archive_text(pc_with({arch("av1", 2, false)})),
           std::string("Old matches stay as they were recorded for now. This PC can shrink them to AV1 once "
                       "Microsoft's free AV1 Video Extension is installed."));
  CHECK_EQ(bench_archive_text(pc_with({arch("av1", 0.2), arch("vvc", 0.1, false)})),
           std::string("Old matches stay as they were recorded, because this PC can't shrink them well. "
                       "AV1 is too slow here. Windows can't play H.266 on this PC."));
  CHECK_EQ(bench_archive_text(pc_with({})), std::string(""));
}

TEST("benchmark: first setup turns shrinking off when nothing passed, Settings never does") {
  Config c = Config::defaults();
  apply_recommended(c, pc_with({arch("av1", 2, false)}), true);
  CHECK(!c.archive_enabled);
  c = Config::defaults();
  apply_recommended(c, pc_with({arch("av1", 2, false)}), false);
  CHECK(c.archive_enabled);
  CHECK_EQ(c.archive_codec, std::string("av1"));
  apply_recommended(c, pc_with({arch("av1", 2, false), arch("hevc", 9)}), false);
  CHECK_EQ(c.archive_codec, std::string("hevc"));
  c = Config::defaults();
  apply_recommended(c, pc_with({}), true);  // not tested: left alone
  CHECK(c.archive_enabled);
}

TEST("benchmark: the archive part is saved, and results from before it still load") {
  auto r = pc_with({arch("av1", 8.3, true, true, true), arch("vvc", 0.2)});
  auto back = bench_from_json(bench_to_json(r));
  CHECK(back.has_value());
  CHECK_EQ(back->archive_codec, std::string("av1"));
  CHECK(back->archive[0].hw_encoder);
  CHECK_EQ(bench_archive_text(*back), bench_archive_text(r));
  auto old = bench_to_json(r);
  old.erase("archive");
  CHECK(bench_from_json(old).has_value());
}
