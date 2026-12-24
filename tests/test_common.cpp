#include "testing.h"
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <thread>
#include "gl/background.h"
#include "gl/config.h"
#include "gl/games.h"
#include "gl/highlights.h"
#include "gl/json_safe.h"
#include "gl/limiter.h"
#include "gl/live_mix.h"
#include "gl/schedule.h"
#include "gl/session.h"
#include "gl/storage_policy.h"
#include "gl/util.h"
#include "gl/version.h"

using namespace gl;
using nlohmann::json;

TEST("version: build stamp is present and serialises") {
  auto b = this_build();
  CHECK(!b.version.empty());
  CHECK(b.build >= 0);
  auto j = build_to_json(b);
  auto back = build_from_json(j);
  CHECK(back.has_value());
  CHECK_EQ(back->build, b.build);
  CHECK_EQ(back->version, b.version);
  CHECK(version_shown().starts_with(version_name() + ", build "));
  CHECK(version_full().find(std::to_string(b.build)) != std::string::npos);
}

TEST("version: compare builds") {
  CHECK(compare_builds(57, 57) == BuildMatch::Same);
  CHECK(compare_builds(55, 57) == BuildMatch::ClientOlder);
  CHECK(compare_builds(58, 57) == BuildMatch::ClientNewer);
  CHECK(!build_from_json(json{{"version", "0.1.0"}}).has_value());
  CHECK(describe_match(BuildMatch::ClientOlder, 55, 57).find("Update the app") != std::string::npos);
}

TEST("util: iso time round trip") {
  int64_t t = 1797740984000;
  auto s = utc_iso(t);
  auto back = parse_utc_iso(s);
  CHECK(back.has_value());
  CHECK_EQ(*back, t);
  CHECK(!parse_utc_iso("nope").has_value());
  CHECK_EQ(format_duration(2530000), std::string("42:10"));
  CHECK_EQ(format_duration(3723000), std::string("1:02:03"));
  CHECK_EQ(format_bytes(3328599654ull), std::string("3.1 GB"));
}

TEST("util: atomic write and read") {
  auto dir = fs::temp_directory_path() / ("gl_test_" + random_hex(4));
  auto f = dir / "a" / "b.json";
  CHECK(atomic_write(f, "hello"));
  CHECK(atomic_write(f, "world"));
  CHECK_EQ(*read_file(f), std::string("world"));
  CHECK(!fs::exists(f.string() + ".tmp"));
  fs::remove_all(dir);
}

TEST("json: a missing or broken file reads as an empty object, never null") {
  // Build 46 closed at start-up: no friend-server file gave null, and
  // null.value() throws. parse_object must always give an object.
  for (const char* t : {"", "null", "[1,2]", "{bad", "42"}) {
    auto j = parse_object(t);
    CHECK(j.is_object());
    CHECK(j.value("server_url", "") == "");
  }
  CHECK(parse_object(R"({"a":"b"})").value("a", "") == "b");
}

TEST("take_over_folder: what the app kept under its old name moves along, nothing is lost") {
  const auto dir = fs::temp_directory_path() / ("gl_test_" + random_hex(4));
  const auto old = dir / "GameLayers", now = dir / "LobbyTapes";
  auto put = [](const fs::path& f, const char* text) { fs::create_directories(f.parent_path()); atomic_write(f, text); };

  CHECK(take_over_folder(old, now) == now);  // nothing there: a new PC
  CHECK(!fs::exists(now));

  put(old / "config.json", "mine");
  put(old / "server" / "device.p12", "key");
  CHECK(take_over_folder(old, now, "config.json") == now);
  CHECK(!fs::exists(old));
  CHECK(read_file(now / "config.json") == "mine");
  CHECK(read_file(now / "server" / "device.p12") == "key");

  // Both are there: only what's missing moves, and nothing is overwritten.
  put(old / "2026-12-01_2010" / "session.json", "a");
  put(old / "config.json", "older");
  CHECK(take_over_folder(old, now, "config.json") == now);
  CHECK(read_file(now / "2026-12-01_2010" / "session.json") == "a");
  CHECK(read_file(now / "config.json") == "mine");
  CHECK(read_file(old / "config.json") == "older");

  // The new place can't be made: the old folder stays in use, untouched.
  put(dir / "file", "x");
  CHECK(take_over_folder(old, dir / "file" / "LobbyTapes") == old);
  CHECK(read_file(old / "config.json") == "older");
  fs::remove_all(dir);
}

TEST("config: defaults include the game packs and decided badge settings") {
  auto c = Config::defaults();
  CHECK_EQ(c.games.size(), size_t{2});
  CHECK_EQ(c.games[0].process, std::string("League of Legends.exe"));
  CHECK_EQ(c.games[1].process, std::string("cs2.exe"));
  CHECK(c.badge_enabled);
  CHECK(c.badge_sound);
  CHECK_EQ(c.storage_cap_gb, 100);
  CHECK_EQ(c.retention_days, 14);
}

TEST("config: round trip keeps unknown keys and fixes bad values") {
  auto c = Config::defaults();
  c.fps = 30;
  c.unknown = {{"future_feature", {{"x", 1}}}};
  auto j = config_to_json(c);
  auto back = config_from_json(j);
  CHECK_EQ(back.fps, 30);
  CHECK(back.unknown.contains("future_feature"));
  json bad = {{"recording", {{"fps", 9999}, {"quality", 5}}}, {"audio", {{"aac_kbps", 1}}}};
  auto fixed = config_from_json(bad);
  CHECK_EQ(fixed.fps, 60);
  CHECK_EQ(fixed.quality, std::string("balanced"));
  CHECK_EQ(fixed.aac_kbps, 160);
}

TEST("config: auto bitrate") {
  CHECK_EQ(auto_bitrate_kbps("balanced", 1920, 1080, 60), 12500);
  CHECK(auto_bitrate_kbps("high", 2560, 1440, 60) > auto_bitrate_kbps("balanced", 2560, 1440, 60));
  CHECK_EQ(auto_bitrate_kbps("light", 640, 360, 30), 2500);
}

TEST("session: markers sorted, duplicates ignored, manual ids increase") {
  Session s;
  s.add_marker({"lol_2", 5000, MarkerSource::Api, "Kill", "high", {}});
  s.add_marker({"lol_1", 1000, MarkerSource::Api, "Death", "normal", {}});
  s.add_marker({"lol_2", 9999, MarkerSource::Api, "Kill", "high", {}});
  CHECK_EQ(s.markers.size(), size_t{2});
  CHECK_EQ(s.markers[0].id, std::string("lol_1"));
  CHECK_EQ(s.next_manual_marker_id(), std::string("m_0001"));
  s.add_marker({"m_0001", 3000, MarkerSource::Manual, "Marker", "high", {}});
  CHECK_EQ(s.next_manual_marker_id(), std::string("m_0002"));
}

TEST("session: save, load, recovery state") {
  Session s;
  s.id = "2026-12-20_2114_lol";
  s.game_id = "lol";
  s.tracks = default_tracks();
  s.files.push_back({"recording.mkv", 0, 60000, 2560, 1440});
  s.add_marker({"m_0001", 1234, MarkerSource::Manual, "Marker", "high", {{"hotkey", true}}});
  auto dir = fs::temp_directory_path() / ("gl_test_" + random_hex(4));
  CHECK(save_session(dir / "session.json", s));
  auto back = load_session(dir / "session.json");
  CHECK(back.has_value());
  CHECK_EQ(back->tracks.size(), size_t{6});
  CHECK_EQ(back->tracks[2].source, std::string("discord"));
  CHECK_EQ(back->markers[0].time_ms, int64_t{1234});
  CHECK(back->markers[0].source == MarkerSource::Manual);
  CHECK(needs_recovery(*back));
  back->state = SessionState::Complete;
  CHECK(!needs_recovery(*back));
  CHECK_EQ(back->duration_ms(), int64_t{60000});
  fs::remove_all(dir);
}

TEST("full mix: game, Discord and mic, never the rest of the system") {
  Session s;
  s.tracks = default_tracks();  // mix, mic, discord, game, system, speakers
  CHECK((full_mix_tracks(s, {-20, -30, -30, -20, -30, -20}) == std::vector<int>{1, 2, 3}));
  CHECK((full_mix_tracks(s, {-20, -30, -30, -120, -30, -20}) == std::vector<int>{5, 1}));       // the game's own track didn't work
  CHECK((full_mix_tracks(s, {-40, -30, -30, -120, -120, -120}) == std::vector<int>{1, 2, 3}));  // nothing played at all
  s.tracks.pop_back();  // before: the speakers were the first track
  CHECK((full_mix_tracks(s, {-20, -30, -30, -20, -30}) == std::vector<int>{1, 2, 3}));
  CHECK((full_mix_tracks(s, {}) == std::vector<int>{1, 2, 3}));
  CHECK((full_mix_tracks(s, {-120, -30, -30, -120, -120}) == std::vector<int>{1, 2, 3}));  // nothing played at all
  CHECK((full_mix_tracks(s, {-20, -30, -30, -120, -30}) == std::vector<int>{0, 1}));       // the game's own track didn't work
  s.tracks = {{0, "Full mix", "mix"}, {1, "Mic", "mic"}};
  CHECK((full_mix_tracks(s, {-20, -30}) == std::vector<int>{0, 1}));
  s.tracks = {{0, "Full mix", "mix"}};
  CHECK(full_mix_tracks(s, {-20}).empty());
}

TEST("tracks that share a sound are never played together") {
  Session s;
  s.tracks = default_tracks();
  enum { Mix, Mic, Discord, Game, Rest, Speakers };
  s.extra["mix_has_mic"] = true;
  CHECK(track_contains(s, Mix, Rest));  // recordings from before
  CHECK(track_contains(s, Mix, Speakers));
  s.extra["mix_no_rest"] = true;
  CHECK(track_contains(s, Mix, Mic));
  CHECK(track_contains(s, Mix, Discord));
  CHECK(track_contains(s, Mix, Game));
  CHECK(!track_contains(s, Mix, Rest));
  CHECK(tracks_overlap(s, Mix, Rest));  // Discord is in both
  CHECK(tracks_overlap(s, Rest, Discord));
  CHECK(tracks_overlap(s, Speakers, Mix));
  CHECK(!tracks_overlap(s, Rest, Game));
  CHECK(!tracks_overlap(s, Mic, Discord));
  CHECK(!tracks_overlap(s, Game, Discord));
  CHECK(!tracks_overlap(s, Mix, Mix));
}

TEST("live mix: tracks line up, whichever comes first") {
  std::vector<float> out;
  LiveMix mix(3, [&](const float* d, int64_t n, int64_t pos) {
    CHECK_EQ(pos * 2, (int64_t)out.size());
    out.insert(out.end(), d, d + n * 2);
  });
  auto part = [](int64_t from, int64_t n, float step) {
    std::vector<float> v;
    for (int64_t i = 0; i < n; ++i) { v.push_back((float)((from + i) % 100) * step); v.push_back(0.001f); }
    return v;
  };
  mix.add(0, part(0, 1000, 0.001f).data(), 1000);
  CHECK(out.empty());  // waits for the others
  mix.add(1, part(0, 300, 0.002f).data(), 300);
  mix.add(2, nullptr, 5000);  // silence
  CHECK_EQ(out.size(), size_t{600});
  mix.add(1, part(300, 700, 0.002f).data(), 700);
  CHECK_EQ(out.size(), size_t{2000});
  mix.finish();
  CHECK_EQ(out.size(), size_t{10000});
  for (int64_t i = 0; i < 1000; ++i) CHECK(std::fabs(out[(size_t)i * 2] - (float)(i % 100) * 0.003f) < 1e-5f);
  CHECK(std::fabs(out[1] - 0.002f) < 1e-6f);
  CHECK_EQ(out[2000 * 2], 0.f);
}

TEST("live mix: a track that stops doesn't hold the others up for good") {
  int64_t given = 0;
  LiveMix mix(2, [&](const float*, int64_t n, int64_t) { given += n; });
  std::vector<float> second(96000, 0.1f);
  for (int i = 0; i < 10; ++i) mix.add(0, second.data(), 48000);
  CHECK_EQ(given, int64_t{48000 * 5});  // five seconds behind
  mix.add(1, second.data(), 48000);     // too late to be heard, and nothing breaks
  mix.finish();
  CHECK_EQ(given, int64_t{48000 * 10});
}

TEST("limiter: quiet sound is untouched, loud sound stays under full scale") {
  Limiter lim;
  float l = 0.5f, r = -0.9f;
  lim.run(l, r);
  CHECK_EQ(l, 0.5f);
  CHECK_EQ(r, -0.9f);
  l = 1.96f; r = 0.98f;
  lim.run(l, r);
  CHECK(l <= 0.981f && l > 0.97f && r < 0.5f);  // both sides turned down alike
  l = r = 0.5f;
  lim.run(l, r);
  CHECK(l < 0.3f);  // comes back smoothly...
  for (int i = 0; i < 48000; ++i) { l = r = 0.5f; lim.run(l, r); }
  CHECK(l > 0.4999f);  // ...and all the way
}

TEST("highlights: window, merge, clamp, normal markers ignored") {
  std::vector<Marker> m = {
      {"a", 100000, MarkerSource::Api, "Kill", "high", {}},
      {"b", 115000, MarkerSource::Api, "Double kill", "high", {}},
      {"c", 300000, MarkerSource::Api, "Death", "normal", {}},
      {"d", 595000, MarkerSource::Api, "Baron", "high", {}},
      {"e", 10000, MarkerSource::Manual, "Marker", "high", {}},
  };
  auto h = build_highlights(m, 600000, 30000, 10000);
  CHECK_EQ(h.size(), size_t{3});
  CHECK_EQ(h[0].start_ms, int64_t{0});      // clamped at start
  CHECK_EQ(h[0].end_ms, int64_t{20000});
  CHECK_EQ(h[1].start_ms, int64_t{70000});  // merged a + b
  CHECK_EQ(h[1].end_ms, int64_t{125000});
  CHECK_EQ(h[1].marker_ids.size(), size_t{2});
  CHECK_EQ(h[2].end_ms, int64_t{600000});   // clamped at end
}

TEST("storage: oldest first, kept and recording never removed") {
  std::vector<StoredSession> s = {
      {"new", 30, 1, false, false, false},
      {"old_kept", 30, 30, true, false, false},
      {"old", 30, 20, false, false, false},
      {"live", 30, 0, false, true, false},
  };
  auto p = plan_cleanup(s, 70);
  CHECK_EQ(p.remove.size(), size_t{2});
  CHECK_EQ(p.remove[0], std::string("old"));
  CHECK_EQ(p.remove[1], std::string("new"));
  CHECK(!p.still_over_cap);
  auto q = plan_cleanup(s, 20);
  CHECK(q.still_over_cap);
  CHECK(plan_cleanup(s, 1000).remove.empty());
  CHECK(original_may_be_deleted({"x", 1, 20, false, false, true}, 14));
  CHECK(!original_may_be_deleted({"x", 1, 10, false, false, true}, 14));
  CHECK(!original_may_be_deleted({"x", 1, 20, false, false, false}, 14));
}

TEST("storage: with an archive folder old matches move there, and only go when that's full too") {
  using Do = SpaceStep::Do;
  using Steps = std::vector<SpaceStep>;
  auto one = [](const char* id, uint64_t bytes, double age, bool kept = false) { return StoredSession{id, bytes, age, kept, false, false}; };
  const std::vector<StoredSession> main{one("new", 40, 1), one("mid", 40, 5), one("old", 40, 9)};
  // Room in the archive: nothing is lost.
  CHECK(plan_space(main, {}, {100, 100, 1000}) == (Steps{{Do::Move, "old"}}));
  CHECK(plan_space(main, {}, {120, 100, 1000}).empty());
  // The archive is full: its oldest makes room, never one that is newer than what moves in.
  CHECK(plan_space(main, {one("a", 50, 30), one("b", 40, 20)}, {100, 100, 1000}) == (Steps{{Do::RemoveArchived, "a"}, {Do::Move, "old"}}));
  CHECK(plan_space(main, {one("a", 50, 7), one("b", 40, 6)}, {100, 100, 1000}) == (Steps{{Do::RemoveMain, "old"}}));
  // Kept ones stay, also when that means the recording itself has to go. And nothing goes for nothing.
  CHECK(plan_space(main, {one("a", 90, 30, true)}, {100, 100, 1000}) == (Steps{{Do::RemoveMain, "old"}}));
  CHECK(plan_space(main, {one("a", 70, 30, true), one("b", 5, 20)}, {100, 100, 1000}) == (Steps{{Do::RemoveMain, "old"}}));
  // The drive itself is nearly full, though the limit isn't reached.
  CHECK(plan_space(main, {one("a", 30, 30)}, {100, 500, 10}) == (Steps{{Do::RemoveArchived, "a"}, {Do::Move, "old"}}));
  CHECK(plan_space(main, {}, {100, 500, 10}) == (Steps{{Do::RemoveMain, "old"}}));
  CHECK(plan_space(main, {}, {100, 500, UINT64_MAX}) == (Steps{{Do::Move, "old"}}));  // same drive
  // Two have to leave and only one fits: the newer one is saved.
  CHECK(plan_space(main, {}, {50, 50, 1000}) == (Steps{{Do::RemoveMain, "old"}, {Do::Move, "mid"}}));
  // Kept ones alone are over the limit: nothing new goes in, and they still stay.
  CHECK(plan_space(main, {one("a", 200, 30, true)}, {100, 100, 1000}) == (Steps{{Do::RemoveMain, "old"}}));
  // An archive that is over its own limit, and one limit for both folders together.
  CHECK(plan_space({}, {one("a", 60, 30), one("b", 60, 20)}, {100, 100, 1000}) == (Steps{{Do::RemoveArchived, "a"}}));
  CHECK(plan_space(main, {one("a", 60, 30)}, {130, 0, 1000}) == (Steps{{Do::RemoveArchived, "a"}}));
  CHECK(plan_space(main, {one("a", 60, 30, true)}, {150, 0, 1000}) == (Steps{{Do::RemoveMain, "old"}}));
}

TEST("schedule: windows and archive gate") {
  CHECK_EQ(*parse_hhmm("01:30"), 90);
  CHECK(!parse_hhmm("25:00").has_value());
  CHECK(in_window(120, 60, 420));
  CHECK(!in_window(500, 60, 420));
  CHECK(in_window(30, 1320, 360));   // 00:30 inside 22:00-06:00
  CHECK(!in_window(720, 1320, 360));
  ArchiveGate g;
  CHECK(archive_may_run(g, 10, 10, 120, false));
  CHECK(!archive_may_run(g, 10, 10, 120, true));
  CHECK(!archive_may_run(g, 30, 10, 120, false));
  CHECK(!archive_may_run(g, 10, 10, 600, false));
}

TEST("thumbs: big plays first, spread to fill, in order, inside the video") {
  std::vector<Marker> ms;
  Marker a; a.id = "a"; a.time_ms = 600'000; a.weight = "high"; a.label = "Pentakill"; ms.push_back(a);
  Marker b; b.id = "b"; b.time_ms = 601'000; b.weight = "high"; b.label = "Kill"; ms.push_back(b);  // too close to a
  Marker c; c.id = "c"; c.time_ms = 900'000; c.weight = "normal"; ms.push_back(c);
  auto t = pick_thumb_times(ms, 1'800'000, 8);
  CHECK(t.size() == 8);
  bool penta = false;
  for (size_t i = 0; i < t.size(); ++i) {
    CHECK(t[i].time_ms > 0 && t[i].time_ms < 1'800'000);
    if (i) CHECK(t[i].time_ms > t[i - 1].time_ms);
    if (t[i].label == "Pentakill") penta = true;
    CHECK(t[i].label != "Kill");
  }
  CHECK(penta);
  CHECK(pick_thumb_times({}, 1000, 8).empty());
  CHECK(pick_thumb_times({}, 20'000, 4).size() == 4);
}

TEST("games: names for games without a game pack") {
  CHECK(games::display_name("Deep Rock Galactic", "", "", "FSD-Win64-Shipping.exe") == "Deep Rock Galactic");
  CHECK(games::display_name("", "", "", "DeepRock-Win64-Shipping.exe") == "DeepRock");
  CHECK(games::display_name("BootstrapPackagedGame", "UnrealGame", "Hollow Knight", "x.exe") == "Hollow Knight");
  CHECK(games::display_name("Unity Player", "", "Hollow Knight", "hollow_knight.exe") == "Hollow Knight");
  CHECK(games::display_name("Celeste (64-bit)", "", "", "Celeste.exe") == "Celeste");
  CHECK(games::display_name("", "", "", "") == "Game");
  CHECK(games::slug("Deep Rock Galactic") == "deeprockgalactic");
  CHECK(games::slug("!!!") == "game");
  CHECK(games::is_never_a_game("Chrome.EXE"));
  CHECK(games::is_never_a_game("LeagueClientUx.exe"));
  CHECK(!games::is_never_a_game("League of Legends.exe"));
  CHECK(!games::is_never_a_game("FSD-Win64-Shipping.exe"));
}

#include "gl/audio_match.h"

namespace {
gl::Envelope env_of(int seed, int len, int shift = 0) {
  gl::Envelope e(len, -80.f);
  unsigned x = (unsigned)seed * 2654435761u + 12345u;
  for (int i = 0; i < len; ++i) {
    x = x * 1103515245u + 12345u;
    if ((x >> 16) % 3 == 0) e[i] = -60.f + (float)((x >> 8) % 50);
  }
  if (shift > 0) { e.insert(e.begin(), shift, -80.f); e.resize(len); }
  return e;
}
}  // namespace

TEST("audio match: finds tracks Windows lists backwards") {
  std::vector<gl::Envelope> file, win;
  for (int k = 0; k < 6; ++k) file.push_back(env_of(k + 1, 400));
  for (int k = 5; k >= 0; --k) win.push_back(env_of(k + 1, 400, 1));  // reversed, a window late
  auto m = gl::match_tracks(file, win);
  CHECK_EQ((int)m.size(), 6);
  for (int k = 0; k < 6; ++k) CHECK_EQ(m[k], 5 - k);
}

TEST("audio match: shuffled order and a silent track") {
  std::vector<gl::Envelope> file;
  for (int k = 0; k < 5; ++k) file.push_back(env_of(k + 7, 300));
  file.push_back(gl::Envelope(300, -80.f));
  const int perm[6] = {2, 0, 5, 1, 4, 3};  // win[perm[k]] = file[k]
  std::vector<gl::Envelope> win(6);
  for (int k = 0; k < 6; ++k) win[perm[k]] = file[k];
  auto m = gl::match_tracks(file, win);
  for (int k = 0; k < 6; ++k) CHECK_EQ(m[k], perm[k]);
}

TEST("audio match: identical tracks keep the plain order") {
  std::vector<gl::Envelope> file{env_of(1, 200), env_of(1, 200), env_of(2, 200)};
  auto m = gl::match_tracks(file, file);
  CHECK_EQ(m[0], 0);
  CHECK_EQ(m[1], 1);
  CHECK_EQ(m[2], 2);
}

TEST("quality templates: lowest to highest, match and size") {
  const auto& t = gl::quality_templates();
  CHECK_EQ((int)t.size(), 5);
  CHECK_EQ(std::string(t[0].name), std::string("Minion"));
  CHECK_EQ(std::string(t[4].name), std::string("Elder Dragon"));
  gl::Config c;
  CHECK(gl::matching_template(c) && std::string(gl::matching_template(c)->id) == "dragon");  // new installs
  gl::apply_template(c, t[3]);
  CHECK_EQ(c.max_height, 1440);
  CHECK(gl::matching_template(c) == &t[3]);
  c.fps = 144;
  CHECK(gl::matching_template(c) == nullptr);  // custom
  CHECK(std::abs(gl::gb_per_hour(10000) - 4.5) < 0.01);
  int w = 0, h = 0;
  gl::recording_size(2560, 1440, 720, &w, &h);
  CHECK_EQ(w, 1280); CHECK_EQ(h, 720);
  gl::recording_size(1920, 1080, 1440, &w, &h);  // never scaled up
  CHECK_EQ(w, 1920); CHECK_EQ(h, 1080);
  gl::recording_size(3440, 1441, 1080, &w, &h);  // even sizes
  CHECK(w % 2 == 0 && h == 1080);
  // Old settings without max_height keep recording at the game's size.
  auto old = gl::config_from_json(nlohmann::json{{"recording", {{"fps", 60}, {"bitrate_kbps", 0}}}});
  CHECK_EQ(old.max_height, 0);
  auto back = gl::config_from_json(gl::config_to_json(c));
  CHECK_EQ(back.max_height, 1440);
}

TEST("background: every job runs exactly once, however short") {
  int wrong = 0;
  for (int round = 0; round < 200; ++round) {
    auto ran = std::make_shared<std::array<std::atomic<int>, 32>>();
    auto done = std::make_shared<std::atomic<int>>(0);
    for (int i = 0; i < 32; ++i)
      background([ran, done, i] {
        ++(*ran)[i];
        ++*done;
      });
    for (int w = 0; w < 5000 && *done < 32; ++w) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    for (auto& r : *ran) wrong += r != 1;
  }
  CHECK_EQ(wrong, 0);
}
