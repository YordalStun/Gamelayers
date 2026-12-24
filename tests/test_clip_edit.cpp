#include "testing.h"
#include "gl/clip_edit.h"
#include "gl/config.h"

using namespace gl;

TEST("clip: Set in and Set out jump to the moment, and past the other end the clip moves along") {
  ClipEdit c(340'000, 372'000, 1'860'000);
  c.set_in(350'300);
  CHECK_EQ(c.in(), int64_t{350'300});
  CHECK_EQ(c.out(), int64_t{372'000});
  c.set_out(360'300);
  CHECK_EQ(c.out(), int64_t{360'300});
  c.set_out(340'300);  // before the start: ten seconds long, ending here
  CHECK_EQ(c.in(), int64_t{330'300});
  CHECK_EQ(c.out(), int64_t{340'300});
  c.set_in(500'000);   // after the end: ten seconds long, starting here
  CHECK_EQ(c.in(), int64_t{500'000});
  CHECK_EQ(c.out(), int64_t{510'000});
  c.undo();
  CHECK_EQ(c.out(), int64_t{340'300});
  c.undo(); c.undo(); c.undo();
  CHECK(c.in() == 340'000 && c.out() == 372'000 && !c.can_undo());
  c.set_in(1'859'900);  // at the very end there's still a second
  CHECK(c.in() == 1'859'000 && c.out() == 1'860'000);
  c.set_out(10);        // and at the very start
  CHECK(c.in() == 0 && c.out() == 1000);
  c.drag_in(5000);
  CHECK_EQ(c.in(), int64_t{0});
  ClipEdit tiny(0, 0, 200);  // a recording shorter than the shortest clip doesn't break it
  CHECK(tiny.in() == 0 && tiny.out() == 1000);
}

TEST("clip: a drag is one step back, and one that went nowhere is none") {
  ClipEdit c(10'000, 20'000, 60'000);
  c.begin_change();
  for (int i = 0; i < 50; ++i) c.drag_out(20'000 + i * 100);
  CHECK_EQ(c.out(), int64_t{24'900});
  c.undo();
  CHECK_EQ(c.out(), int64_t{20'000});
  c.set_in(12'000);
  c.begin_change();
  c.undo();
  CHECK_EQ(c.in(), int64_t{10'000});
}

TEST("clip: a view is cut in until the next cut, and every part starts with its own normal sound") {
  ClipEdit c(340'000, 372'000, 1'860'000);
  CHECK(!c.crew());
  CHECK(!c.cut(345'000, ""));  // it already shows you
  c.mix(0).volume[(size_t)ClipSound::Discord] = 0.4f;
  CHECK(c.cut(343'000, "ana"));
  CHECK(c.cut(347'500, ""));
  CHECK(c.cut(359'000, "bo"));
  CHECK(c.cut(363'500, ""));
  CHECK_EQ(c.parts().size(), size_t{5});
  CHECK_EQ(c.who_at(342'999), std::string(""));
  CHECK_EQ(c.who_at(343'000), std::string("ana"));
  CHECK_EQ(c.who_at(400'000), std::string(""));
  CHECK_EQ(c.parts()[0].mix.loud(ClipSound::Discord), 0.4f);
  for (int i = 1; i < 5; ++i) CHECK(c.parts()[(size_t)i].mix == ClipMix{});
  CHECK_EQ(c.parts()[1].mix.loud(ClipSound::Rest), 0.f);  // Discord is in there too
  CHECK(!c.parts()[1].mix.discord_twice());
  // In the middle of my part: Ana until Bo, who was coming anyway.
  CHECK(c.cut(350'000, "ana"));
  CHECK_EQ(c.parts().size(), size_t{6});
  CHECK_EQ(c.who_at(358'999), std::string("ana"));
  CHECK_EQ(c.who_at(359'000), std::string("bo"));
  c.undo();
  // Straight to the one that comes next: that part starts sooner and keeps its sound.
  c.mix(3).volume[(size_t)ClipSound::Game] = 0.2f;
  CHECK(c.cut(352'000, "bo"));
  CHECK_EQ(c.parts().size(), size_t{5});
  CHECK_EQ(c.parts()[3].at_ms, int64_t{352'000});
  CHECK_EQ(c.parts()[3].mix.loud(ClipSound::Game), 0.2f);
  // On a cut: that cut changes, no sliver of a part appears.
  CHECK(c.cut(343'100, "bo"));
  CHECK_EQ(c.parts()[1].who, std::string("bo"));
  CHECK_EQ(c.parts()[1].at_ms, int64_t{343'000});
  CHECK(c.cut(342'900, "ana"));
  CHECK_EQ(c.parts().size(), size_t{5});
  CHECK_EQ(c.parts()[1].who, std::string("ana"));
}

TEST("clip: cuts move, go away, and the pieces are what's inside the clip") {
  ClipEdit c(10'000, 30'000, 60'000);
  c.cut(5'000, "ana");
  c.cut(15'000, "");
  c.cut(20'000, "bo");
  c.cut(40'000, "ana");
  auto p = c.pieces();
  CHECK_EQ(p.size(), size_t{3});
  CHECK(p[0].from_ms == 10'000 && p[0].to_ms == 15'000 && c.parts()[(size_t)p[0].part].who == "ana");
  CHECK(p[1].from_ms == 15'000 && p[1].to_ms == 20'000 && c.parts()[(size_t)p[1].part].who == "");
  CHECK(p[2].from_ms == 20'000 && p[2].to_ms == 30'000 && c.parts()[(size_t)p[2].part].who == "bo");
  c.move_cut(3, 99'000);  // never past the next one
  CHECK_EQ(c.parts()[3].at_ms, int64_t{39'700});
  c.move_cut(3, 0);
  CHECK_EQ(c.parts()[3].at_ms, int64_t{15'300});
  c.remove_cut(2);        // between Ana and Bo: Ana goes on
  CHECK_EQ(c.parts().size(), size_t{4});
  c.change_part(2, "ana");  // Bo's part is Ana's now, and hers melt together
  CHECK_EQ(c.parts().size(), size_t{2});
  c.mix(1).volume[0] = 0.5f;
  c.cut(20'000, "");
  c.cut(25'000, "ana");
  CHECK(!(c.parts()[1].mix == c.parts()[3].mix));
  c.spread_mix(1);
  CHECK(c.parts()[1].mix == c.parts()[3].mix);
  c.one_view();
  CHECK(!c.crew());
  c.undo();
  CHECK_EQ(c.parts().size(), size_t{4});
  int64_t sum = 0;
  for (auto& x : c.pieces()) sum += x.to_ms - x.from_ms;
  CHECK_EQ(sum, c.out() - c.in());
}

TEST("clip: For Discord always fits, and looks as good as the length allows") {
  ClipSaving d;
  d.discord = true;
  int last_h = 9999;
  for (int sec : {1, 5, 10, 25, 32, 45, 60, 90, 120, 180, 300, 600, 1200, 1800}) {
    const auto o = plan_clip(d, sec * 1000, 2560, 1440, 60, 40'000, true);
    CHECK(o.bytes <= kDiscordFreeBytes * 96 / 100 || o.height == 360);
    CHECK(o.height <= last_h && o.height % 2 == 0 && o.width % 2 == 0);
    CHECK(!o.copy_video);
    last_h = o.height;
  }
  const auto half = plan_clip(d, 25'000, 1920, 1080, 60, 25'000, true);
  CHECK(half.height == 1080 && half.fps == 60 && half.softness == 0);
  CHECK_EQ(plan_clip(d, 50'000, 1920, 1080, 60, 25'000, true).height, 720);
  CHECK_EQ(plan_clip(d, 100'000, 1920, 1080, 60, 25'000, true).softness, 1);
  CHECK_EQ(plan_clip(d, 600'000, 1920, 1080, 60, 25'000, true).softness, 3);
  const auto small = plan_clip(d, 20'000, 1280, 720, 30, 5'000, true);  // never larger than what was recorded
  CHECK(small.height == 720 && small.width == 1280 && small.fps == 30);
}

TEST("clip: the qualities get smaller, AV1 smaller still, and Original isn't encoded again") {
  auto plan = [](ClipQuality q, ClipFormat f, bool one = true) { return plan_clip({q, f, false}, 32'000, 2560, 1440, 60, 40'000, one); };
  const auto o = plan(ClipQuality::Original, ClipFormat::Mp4), h = plan(ClipQuality::High, ClipFormat::Mp4), m = plan(ClipQuality::Medium, ClipFormat::Mp4), s = plan(ClipQuality::Small, ClipFormat::Mp4);
  CHECK(o.copy_video && !h.copy_video);
  CHECK(!plan(ClipQuality::Original, ClipFormat::Mp4, false).copy_video);     // several views: drawn into one size
  CHECK(!plan(ClipQuality::Original, ClipFormat::Mp4Av1).copy_video);
  CHECK(plan(ClipQuality::Original, ClipFormat::Mkv).copy_video);
  CHECK(o.bytes > h.bytes && h.bytes > m.bytes && m.bytes > s.bytes);
  CHECK(h.width == 1920 && h.height == 1080 && m.height == 720 && s.fps == 30);
  CHECK(plan(ClipQuality::High, ClipFormat::Mp4Av1).bytes < h.bytes * 7 / 10);
  const auto low = plan_clip({ClipQuality::High, ClipFormat::Mp4, false}, 32'000, 1024, 768, 30, 3'000, true);
  CHECK(low.width == 1024 && low.height == 768 && low.fps == 30 && low.video_kbps <= 3'000);
}

TEST("clip: any screen shape fills the frame without stretching") {
  const double wide = 16.0 / 9;
  auto all = crop_to_fill(2560, 1440, wide, 0.5f);
  CHECK(all.w == 2560 && all.h == 1440);
  auto super = crop_to_fill(5120, 1440, wide, 0.5f);  // 32:9: the middle half
  CHECK(super.w == 2560 && super.h == 1440 && super.x == 1280 && super.y == 0);
  CHECK_EQ(crop_to_fill(5120, 1440, wide, 0).x, 0);
  CHECK_EQ(crop_to_fill(5120, 1440, wide, 1).x, 2560);
  auto ultra = crop_to_fill(3440, 1440, wide, 0.5f);  // 21:9
  CHECK(ultra.w == 2560 && ultra.x == 440);
  auto old = crop_to_fill(1280, 1024, wide, 0.5f);    // 5:4: some off the top and bottom
  CHECK(old.w == 1280 && old.h == 720 && old.y == 152);
  for (int w : {800, 1024, 1366, 1920, 2560, 3440, 5120})
    for (int h : {600, 768, 1080, 1440})
      for (float pan : {0.f, 0.33f, 1.f, 7.f}) {
        const auto r = crop_to_fill(w, h, wide, pan);
        CHECK(r.x >= 0 && r.y >= 0 && r.x + r.w <= w && r.y + r.h <= h && r.x % 2 == 0 && r.y % 2 == 0);
        CHECK(std::abs((double)r.w / r.h - wide) < 0.02);
      }
}

TEST("clip: a slider for each sound, never the full mix on top of them") {
  Session s;
  s.tracks = default_tracks();
  auto kinds = [&] {
    std::string out;
    for (auto& t : clip_tracks(s)) out += (out.empty() ? "" : ", ") + std::to_string(t.track) + " " + sound_name(t.kind);
    return out;
  };
  int game = -1, discord = -1, mic = -1, rest = -1, speakers = -1;
  for (int i = 0; i < (int)s.tracks.size(); ++i) {
    const auto& x = s.tracks[(size_t)i].source;
    (x == "game" ? game : x == "discord" ? discord : x == "mic" ? mic : x == "system" ? rest : x == "speakers" ? speakers : i) = i;
  }
  auto n = [](int i) { return std::to_string(i); };
  CHECK_EQ(kinds(), n(game) + " Game, " + n(discord) + " Discord, " + n(mic) + " Mic, " + n(rest) + " Rest of system");
  // The game wouldn't let its own sound be recorded: then it's only in what the speakers played.
  nlohmann::json lv = nlohmann::json::array();
  for (int i = 0; i < (int)s.tracks.size(); ++i) lv.push_back(i == game ? -120.0 : -20.0);
  s.extra["track_levels"] = lv;
  CHECK_EQ(kinds(), n(speakers) + " Everything, " + n(mic) + " Mic");
  // Silent everywhere is a quiet match, not a problem.
  for (auto& x : s.extra["track_levels"]) x = -120.0;
  CHECK_EQ(clip_tracks(s).size(), (size_t)4);
  s.extra.erase("track_levels");
  // Older ones: a mix and the mic, which is in the mix already or not.
  s.tracks = {{0, "Full mix", "mix"}, {1, "Mic", "mic"}};
  CHECK_EQ(kinds(), std::string("0 Everything, 1 Mic"));
  s.extra["mix_has_mic"] = true;
  CHECK_EQ(kinds(), std::string("0 Everything"));
  s.tracks.push_back({2, "Without your mic", "speakers"});
  CHECK_EQ(kinds(), std::string("2 Everything, 1 Mic"));
  s.tracks.clear();
  CHECK_EQ(kinds(), std::string("0 Everything"));
}

TEST("clip: any title makes a file name Windows takes") {
  CHECK_EQ(file_name_for("Triple kill mid"), std::string("Triple kill mid"));
  CHECK_EQ(file_name_for("  5:40 / \"nice\"?  "), std::string("5 40 nice"));
  CHECK_EQ(file_name_for("what..."), std::string("what"));
  CHECK_EQ(file_name_for(""), std::string("Clip"));
  CHECK_EQ(file_name_for("???"), std::string("Clip"));
  CHECK_EQ(file_name_for("con"), std::string("Clip con"));
  CHECK_EQ(file_name_for("COM1.mp4"), std::string("Clip COM1.mp4"));
  CHECK_EQ(file_name_for("Console"), std::string("Console"));
  std::string longer;
  for (int i = 0; i < 80; ++i) longer += "\xC3\xA4";
  const auto cut = file_name_for(longer);
  CHECK_EQ(cut.size(), (size_t)120);
  CHECK_EQ(file_name_for("a" + longer).size() % 2, (size_t)1);  // never half a letter
}

TEST("clip: the last choices are remembered") {
  Config c = Config::defaults();
  CHECK_EQ(c.clip_quality, std::string("high"));
  c.clips_dir = "D:\\Montage";
  c.clip_quality = to_string(ClipQuality::Original);
  c.clip_format = to_string(ClipFormat::Mp4Av1);
  const Config d = config_from_json(config_to_json(c));
  CHECK_EQ(d.clips_dir, std::string("D:\\Montage"));
  CHECK(clip_quality_from(d.clip_quality) == ClipQuality::Original);
  CHECK(clip_format_from(d.clip_format) == ClipFormat::Mp4Av1);
  CHECK(clip_quality_from("nonsense") == ClipQuality::High);
}

TEST("clip: a friend gets the same sliders from what the server says about the tracks") {
  Session s;
  s.tracks = default_tracks();
  auto same = [&] {  // the whole recording, as it is
    return clip_tracks(track_names(s)) == clip_tracks(s);
  };
  auto names = [&] {
    std::vector<std::string> out;
    for (auto& t : shared_tracks(s)) out.push_back(t.name);
    return out;
  };
  CHECK(same());
  // The small copy: the mix for watching, and what a clip can turn up and down. Not what else played on that PC.
  CHECK(names() == (std::vector<std::string>{"Full mix", "Game", "Discord", "Mic"}));
  CHECK_EQ(shared_tracks(s)[0].track, 0);
  auto kinds = clip_tracks(names());
  CHECK_EQ(kinds.size(), (size_t)3);
  CHECK(kinds[0] == (ClipTrack{1, ClipSound::Game}) && kinds[2] == (ClipTrack{3, ClipSound::Mic}));
  // The game's own track is silent.
  nlohmann::json lv = nlohmann::json::array();
  for (auto& t : s.tracks) lv.push_back(t.source == "game" ? -120.0 : -20.0);
  s.extra["track_levels"] = lv;
  CHECK(same());
  CHECK(names() == (std::vector<std::string>{"Full mix", "Everything but your mic", "Mic"}));
  s.extra.erase("track_levels");
  // An older recording: a mix without the mic, and the mic.
  s.tracks = {{0, "Full mix", "mix"}, {1, "Mic", "mic"}};
  CHECK(same());
  CHECK(names() == (std::vector<std::string>{"Everything but your mic", "Mic"}));
  s.extra["mix_has_mic"] = true;
  CHECK(same());
  // From an older version, or nothing known at all: one slider.
  for (auto& old : {std::vector<std::string>{"Full mix"}, std::vector<std::string>{}}) CHECK(clip_tracks(old) == (std::vector<ClipTrack>{{0, ClipSound::All}}));
}

TEST("clip: where the picture is inside a friend's video") {
  const std::vector<PictureSpan> s{{0, {0, 0, 1280, 720}}, {90'000, {160, 0, 960, 720}}, {200'500, {0, 180, 1280, 360}}};
  const auto t = spans_to_text(s);
  CHECK(spans_from_text(t) == s);
  auto at = [&](int64_t ms) { const CropRect r = picture_at(s, ms, 1280, 720); return std::to_string(r.x) + " " + std::to_string(r.y) + " " + std::to_string(r.w) + " " + std::to_string(r.h); };
  CHECK_EQ(at(0), "0 0 1280 720");
  CHECK_EQ(at(89'999), "0 0 1280 720");
  CHECK_EQ(at(90'000), "160 0 960 720");
  CHECK_EQ(at(500'000), "0 180 1280 360");
  // Somebody else's comment, or half of ours: the whole frame.
  for (auto bad : {"", "picture", "picture ", "made with love", "picture 1,2,3", "picture 0,0,0,1280,720x", "picture 0,-4,0,1280,720", "picture 0,0,0,99999999999,720"}) CHECK(spans_from_text(bad).empty());
  CHECK_EQ(picture_at({}, 5, 640, 360).w, 640);
  CHECK_EQ(picture_at({{0, {1000, 0, 960, 720}}}, 5, 1280, 720).w, 1280);  // it would stick out: nonsense
}
