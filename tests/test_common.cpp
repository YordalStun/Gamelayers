#include "testing.h"
#define FAIL(what) gltest::fail(__FILE__, __LINE__, what)
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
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
#ifdef _WIN32
#include <windows.h>
#endif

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

#ifdef _WIN32
  // Something else holds a file for a moment (a virus scan): it waits, and still moves everything.
  put(old / "2026-12-02_2010" / "recording.mp4", "b");
  HANDLE held = CreateFileW((old / "2026-12-02_2010" / "recording.mp4").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(held != INVALID_HANDLE_VALUE);
  std::thread lets_go([&] { Sleep(500); CloseHandle(held); });
  CHECK(take_over_folder(old, now) == now);
  lets_go.join();
  CHECK(read_file(now / "2026-12-02_2010" / "recording.mp4") == "b");
  CHECK(!fs::exists(old));
  // Held for good: Windows moves nothing then. Whichever folder is used from now on, the recording is in it.
  fs::rename(now, old);
  held = CreateFileW((old / "2026-12-02_2010" / "recording.mp4").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  const auto used = take_over_folder(old, now);
  CloseHandle(held);
  CHECK(read_file(used / "2026-12-02_2010" / "recording.mp4") == "b");
  fs::remove_all(dir);
#endif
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
  CHECK(games::is_never_a_game("Claude.exe"));
  CHECK(games::is_app_window("Chrome_WidgetWin_1", false, false));  // Claude, also with F11
  CHECK(games::is_app_window("Notepad", true, true));
  CHECK(!games::is_app_window("UnityWndClass", false, false));  // borderless
  CHECK(!games::is_app_window("UnrealWindow", true, false));
  CHECK(!games::is_app_window("Valve001", false, true));
}

TEST("games: every game has ten lines that read well after a number") {
  std::set<std::string_view> all;
  CHECK(games::all_lines().size() >= 340);
  for (auto& g : games::all_lines()) {
    const std::string who(g.names[0]);
    if (g.lines.size() != 10) FAIL(who + ": not ten lines");
    std::set<std::string_view> own(g.lines.begin(), g.lines.end());
    if (own.size() != g.lines.size()) FAIL(who + ": the same line twice");
    for (auto l : g.lines) {
      if (l.empty() || l.size() > 48) FAIL(who + ": too long: " + std::string(l));
      // "45 66 days to live" doesn't read; "45 0/10 power spikes" was liked.
      if (std::isdigit((unsigned char)l[0]) && !l.starts_with("0/10")) FAIL(who + ": starts with a number: " + std::string(l));
    }
    for (auto n : g.names) {
      if (!all.insert(n).second) FAIL(std::string(n) + ": listed twice");
      if (games::lines_for(n) != &g) FAIL(std::string(n) + ": finds another game's lines");
    }
  }
}

TEST("games: the whole wish list has lines, and its tools are never recorded") {
  static const char* wanted[] = {
      "Counter-Strike 2", "Dota 2", "Path of Exile 2", "PUBG: BATTLEGROUNDS", "ROB RUN", "Deadlock", "Bongo Cat", "Team Fortress 2",
      "Tom Clancy's Rainbow Six Siege", "Crab Game", "Marvel Rivals", "Slay the Spire 2", "Call of Duty\302\256", "Wallpaper Engine",
      "Apex Legends\342\204\242", "Warframe", "TBH: Task Bar Hero", "Rust", "AION 2", "Limbus Company", "VRChat", "War Thunder", "Overwatch\302\256",
      "Stardew Valley", "Dead by Daylight", "Palworld", "Cyberpunk 2077", "Baldur's Gate 3", "Red Dead Redemption 2", "Left 4 Dead 2",
      "HELLDIVERS\342\204\242 2", "Grand Theft Auto V Enhanced", "Geometry Dash", "Crosshair X", "Project Zomboid", "ARC Raiders",
      "EA SPORTS FC\342\204\242 27", "Hollow Knight: Silksong", "Delta Force", "WARDOGS", "ARK: Survival Ascended", "Terraria", "ELDEN RING", "DayZ",
      "Sid Meier\342\200\231s Civilization\302\256 VI", "Football Manager 27", "Grand Theft Auto V Legacy", "The Binding of Isaac: Rebirth",
      "The Elder Scrolls V: Skyrim Special Edition", "RimWorld", "Probably Stolen - Cyberpunk Shopkeeper Sim", "Hearts of Iron IV", "Valheim",
      "Battlefield\342\204\242 6", "Melvor Idle 2: A RuneScape Adventure", "Mount & Blade II: Bannerlord", "The Sims\342\204\242 4", "tModLoader",
      "Moon Sweepers", "Garry's Mod", "Rocket League\302\256", "Monster Hunter Wilds", "MapleStory", "Don't Starve Together", "FINAL FANTASY XIV Online",
      "The Isle", "Dirt Town", "R.E.P.O.", "Total War: WARHAMMER III", "Destiny 2", "Age of Empires II: Definitive Edition", "NARAKA: BLADEPOINT",
      "7 Days to Die", "BeamNG.drive", "Escape from Tarkov", "Enshrouded", "Unturned", "Phantom Blade Zero", "OBS Studio", "Blender", "Satisfactory",
      "Black Desert", "Dressmaker", "Marathon", "Euro Truck Simulator 2", "EA SPORTS FC\342\204\242 26", "Hollow Knight", "Crusader Kings III",
      "Wuthering Waves", "Schedule I", "The Witcher 3: Wild Hunt \342\200\224 Remastered", "THE FINALS",
      "\345\245\207\345\205\275\346\235\202\350\264\247\351\223\272", "Farming Simulator 25", "Warhammer 40,000: Dawn of War IV", "ARK: Survival Evolved",
      "PEAK", "NBA 2K27", "Stellaris", "Sid Meier's Civilization\302\256 V", "Fortnite", "Minecraft", "Roblox", "League of Legends", "VALORANT",
      "Teamfight Tactics", "World of Warcraft", "Diablo IV", "Hearthstone", "StarCraft II", "Heroes of the Storm", "Genshin Impact", "Honkai: Star Rail",
      "Zenless Zone Zero", "Old School RuneScape", "RuneScape", "World of Tanks", "World of Warships", "Forza Horizon 6", "Gears of War: E-Day",
      "Halo Infinite", "Sea of Thieves", "Microsoft Flight Simulator 2024", "Starfield", "DOOM: The Dark Ages", "Call of Duty: Modern Warfare 4",
      "Assassin's Creed Black Flag Resynced", "Anno 1800", "The Division 2", "Watch Dogs: Legion", "Alan Wake 2", "Fall Guys", "Trackmania",
      "Magic: The Gathering Arena", "Star Wars: The Old Republic", "Guild Wars 2", "EVE Online", "Albion Online", "iRacing", "Assetto Corsa Competizione",
      "Star Citizen", "Tarkov Arena", "Smite 2", "Rogue Company", "Dragon Age: The Veilguard", "Star Wars Jedi: Survivor", "It Takes Two", "F1 25",
      "Dead Space", "Resident Evil Requiem", "PlanetSide 2", "Monster Hunter: World", "Prison Architect", "3DMark", "Phasmophobia", "Evolve Stage 2",
      "OpenTTD", "Lethal Company", "Portal 2", "Cities: Skylines", "Space Engineers", "Dying Light 2: Reloaded Edition", "Planet Coaster",
      "The Last of Us\342\204\242 Part I", "Arma 2: Operation Arrowhead", "Far Cry\302\256 3", "Haste", "Rise of the Tomb Raider",
      "Horizon Forbidden West\342\204\242 Complete Edition", "London 2012: The Official Video Game of the Olympic Games", "The Elder Scrolls V: Skyrim",
      "Mirror's Edge", "Tomb Raider", "Guns of Icarus Online", "Risk of Rain 2", "Movavi Video Converter 2024", "Rocksmith\302\256 2014 Edition - Remastered",
      "Assassin's Creed IV Black Flag", "Far Cry\302\256 3 Blood Dragon", "Just Cause 2: Multiplayer Mod", "Dirty Bomb", "Raft", "Big Walk", "Overcooked! 2",
      "Bully: Scholarship Edition", "Robocraft", "Natural Selection 2", "Game Dev Tycoon", "Borderlands 2", "DEAD OR ALIVE 6", "Battlerite", "Among Us",
      "Chivalry: Medieval Warfare", "Abiotic Factor", "RollerCoaster Tycoon 3: Platinum!", "Just Cause 3", "Sanctum 2", "Crazy Machines 2",
      "The Jackbox Party Pack 6", "GONE Fishing", "Cry of Fear", "Warface: Clutch", "Spectre Divide", "Horizon Zero Dawn\342\204\242 Complete Edition",
      "SMITE", "Tom Clancy's Ghost Recon Future Soldier", "Loadout", "Just Cause 2", "The Forest",
      "BIT.TRIP Presents... Runner2: Future Legend of Rhythm Alien", "No More Room in Hell", "THE FINALS PLAYTEST",
      "Monster Hunter Wilds: Ascendance Beta test", "Besiege", "ROUNDS", "UNO", "Paladins", "Battlefield: Bad Company\342\204\242 2", "Arma 2",
      "Blacklight: Retribution", "Dustforce", "Insurgency", "Awesomenauts", "The Jackbox Megapicker", "The Ship", "Infestation: The New Beginning",
      "Happy Wars", "Beat Saber", "Portal", "Gunpoint", "Worms Revolution", "Half-Life 2", "Crawl", "Driver San Francisco", "Subterror",
      "Tiny Tina's Assault on Dragon Keep: A Wonderlands One-shot Adventure", "Slender: The Arrival", "Star Wars: Battlefront 2 (Classic, 2005)",
      "Sir, You Are Being Hunted", "The Long Drive", "Titanfall\302\256 2", "ORION: Prelude", "Hitman: Absolution", "SYNCED", "Predator: Hunting Grounds",
      "NieR:Automata\342\204\242", "ENDLESS Dungeon\342\204\242 \342\200\223 Closed Beta", "Ghostbusters: Sanctum of Slime", "skate.", "theHunter Classic",
      "NEOTOKYO\302\260", "The Jackbox Party Pack 8", "Memoir '44 Online", "Super Splatters", "Dead Space 2", "Heroes & Generals", "DEEP SPACE WAIFU",
      "Sven Co-op", "Trine 2", "The Jackbox Survey Scramble", "Intralism", "Dino D-Day", "Hextech Mayhem: A League of Legends Story\342\204\242",
      "Hotline Miami", "Ace of Spades", "Reus", "Ultra Street Fighter IV", "ZOMBI", "Rayman Origins", "SCP: Secret Laboratory", "Google Earth VR",
      "The Jackbox Party Pack", "Viscera Cleanup Detail: Santa's Rampage", "Fallen Earth Classic", "HAWKEN", "The Jackbox Party Pack 7", "Worms Crazy Golf",
      "Counter-Strike:Global Offensive", "Killing Floor 2", "Drawful 2", "Geometry Wars: Retro Evolved", "Thief", "Wreckfest", "Sniper Elite 3",
      "Portal 2 - The Final Hours", "Vegas Infinite by PokerStars", "The Lab", "DiRT Rally 2.0", "DiRT Rally", "Outlast",
      "Wreckfest Throw-A-Santa + Sneak Peek 2.0", "Sportsfriends", "PAC-MAN Championship Edition DX+",
      "Middle-earth\342\204\242: Shadow of Mordor\342\204\242", "LIV", "One-armed robber", "Street Fighter V", "DLC Quest", "FragPunk", "Hand Simulator",
      "The Darkness II", "Once Human", "ACE - Arena: Cyber Evolution", "Aperture Desk Job", "The Jackbox Party Pack 5", "Planet Zoo", "Papers, Please",
      "Cubemen", "DiRT 3 Complete Edition", "The First Descendant", "SNOW", "Archeblade", "Arma: Cold War Assault Remastered", "Helltaker",
      "The Jackbox Party Pack 4", "Race: The WTCC Game", "Shelter 2", "YouTube VR", "The Binding of Isaac", "Defiance", "TUG", "House Flipper",
      "Aperture Hand Lab", "Arma 2: DayZ Mod", "Monaco", "Muse Dash", "Space Hack", "Half-Life 2 RTX", "The Ship Single Player", "Dead Island: Epidemic",
      "Tomb Raider: Legend", "VeeR VR", "Crucible", "Firefall", "Loadout Campaign Beta", "Tiny and Big: Grandpa's Leftovers",
      "Battlefield\342\204\242 6 Open Beta", "Counter-Strike Nexon", "Grow Home", "Arma 2: Free", "Contraption Maker", "The Cycle: Frontier",
      "Human Fall Flat", "Star Trek Online", "FEZ", "Quake Live", "Cities in Motion", "DeadCore", "Double Action: Boogaloo", "Max Gentlemen", "OlliOlli",
      "Universe Sandbox Legacy", "Floating Point", "Gear Up", "Highguard", "Movavi Video Editor Plus 2021", "Only If", "Project Highrise",
      "Prologue: Go Wayback!", "SKYBOX VR Video Player", "140", "ACE COMBAT\342\204\242 ASSAULT HORIZON Enhanced Edition",
      "Arma 2: Operation Arrowhead Beta (Obsolete)", "Call of Juarez Gunslinger", "Colin McRae Rally", "Dead or Alive 5 Last Round",
      "Deus Ex: Human Revolution - Director's Cut", "DiRT Showdown", "ENSLAVED\342\204\242: Odyssey to the West\342\204\242 Premium Edition", "GRID",
      "GRID 2", "GRID Autosport", "Half-Life 2: Deathmatch", "Half-Life Deathmatch: Source", "Hospital Tycoon", "How to Survive", "Kane & Lynch: Dead Men",
      "Kane & Lynch 2: Dog Days", "La-Mulana", "Lara Croft and the Guardian of Light", "Lost Ark", "MirrorMoon EP", "MURDERED: SOUL SUSPECT\342\204\242",
      "NeuroVoider", "Operation Flashpoint: Dragon Rising", "Operation Flashpoint: Red River", "Overlord", "Overlord: Raising Hell", "Overlord II",
      "Paladins - Public Test", "Pixel Piracy", "Planar Conquest", "PlanetSide 2 - Test", "Platformines", "Quake Champions", "RACE: Caterham Expansion",
      "Ridge Racer\342\204\242 Unbounded", "Rise of the Argonauts", "Rust - Staging Branch", "The Ship Tutorial", "Sleeping Dogs\342\204\242",
      "SMITE - Public Test", "Startopia", "Super Meat Boy"};
  int games_n = 0, tools = 0;
  for (auto* n : wanted) {
    const bool tool = games::is_tool(n);
    tools += tool;
    games_n += !tool;
    if (!tool && !games::lines_for(n)) FAIL(std::string(n) + ": no lines");
  }
  CHECK_EQ(games_n, 392);
  CHECK_EQ(tools, 12);
}

TEST("games: what a number of recordings is called") {
  std::set<std::string> week;
  for (int day = 20'000; day < 20'010; ++day) {
    const auto t = games::recordings_text("Counter-Strike 2", 45, day);
    CHECK(t.starts_with("45 "));
    week.insert(t);
  }
  CHECK_EQ((int)week.size(), 10);  // another one every day, all of them in ten
  CHECK_EQ(games::recordings_text("Counter-Strike 2", 45, 20'000), games::recordings_text("counter-strike 2", 45, 20'000));
  CHECK(games::recordings_text("Rust", 1, 3).starts_with("First of many "));
  CHECK_EQ(games::recordings_text("A game nobody knows", 45, 3), std::string("45 recordings"));
  CHECK_EQ(games::recordings_text("A game nobody knows", 1, 3), std::string("1 recording"));
  CHECK(games::lines_for("Minecraft 1.21.4 - Singleplayer") == games::lines_for("Minecraft"));
  CHECK(games::lines_for("Minecraft* 1.21.4") == games::lines_for("Minecraft"));
  CHECK(games::lines_for("Portal Knights") == nullptr);  // another game, not Portal
  CHECK(games::lines_for("Portal 2") != games::lines_for("Portal"));
  CHECK(games::lines_for("") == nullptr);
  CHECK(!games::is_tool("Live A Live"));
  CHECK(!games::is_tool("Rust"));
}

TEST("games: Steam's own name for a game") {
  const char* acf = "\"AppState\"\n{\n\t\"appid\"\t\t\"3472040\"\n\t\"name\"\t\t\"NBA 2K27\\\"X\\\"\xE2\x84\xA2\"\n\t\"installdir\"\t\t\"NBA 2K27\"\n}\n";
  CHECK_EQ(games::manifest_name(acf, "nba 2k27"), std::string("NBA 2K27\"X\""));
  CHECK_EQ(games::manifest_name(acf, "Rust"), std::string());
  const fs::path lib = fs::temp_directory_path() / "gl-steam-names" / "steamapps";
  fs::create_directories(lib / "common" / "FSD Folder" / "Binaries" / "Win64");
  std::ofstream(lib / "appmanifest_1.acf") << "\"AppState\" { \"name\" \"Other\" \"installdir\" \"Other\" }";
  std::ofstream(lib / "appmanifest_548430.acf") << "\"AppState\" { \"name\" \"Deep Rock Galactic\" \"installdir\" \"FSD Folder\" }";
  CHECK_EQ(games::steam_name(lib / "common" / "FSD Folder" / "Binaries" / "Win64" / "FSD-Win64-Shipping.exe"), std::string("Deep Rock Galactic"));
  CHECK_EQ(games::steam_name(lib / "common" / "Gone" / "gone.exe"), std::string());
  CHECK_EQ(games::steam_name(fs::temp_directory_path() / "game.exe"), std::string());
  fs::remove_all(lib.parent_path());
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
