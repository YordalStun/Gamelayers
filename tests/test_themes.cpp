#include "testing.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "gl/look_change.h"
#include "gl/themes.h"
#include "gl/util.h"

using namespace gl;

static const std::string kSum(64, 'a');
static std::string index_of(const std::string& theme) { return R"({"schema":1,"serial":3,"themes":[)" + theme + "]}"; }
static std::string theme(const std::string& id, const std::string& more = "", const std::string& file = "library.jpg") {
  return R"({"id":")" + id + R"(","name":"A","line":"b","version":1,"min_build":0,)" + more + R"("files":[{"name":")" + file + R"(","size":10,"sha256":")" + kSum + R"("}]})";
}

TEST("themes: the list from GitHub is read, and nothing strange gets in") {
  const auto x = themes::read_index(index_of(theme("cabin", R"("colours":{"night":"#102030","from":"#AABBCC"},)") + "," + theme("cabin") + "," + theme("moon-base")));
  CHECK(x.has_value());
  CHECK_EQ(x->serial, 3);
  CHECK_EQ(x->themes.size(), (size_t)2);  // twice the same id: the first one
  CHECK_EQ(x->themes[0].colours.night, 0x102030u);
  CHECK_EQ(x->themes[0].colours.from, 0xAABBCCu);
  CHECK_EQ(x->themes[0].colours.panel, themes::Colours{}.panel);  // left out: the app's own
  CHECK_EQ(x->themes[0].size(), (int64_t)10);
  // A name becomes a folder on somebody's PC.
  for (const char* id : {"..", "a/b", "a\\\\b", "Cabin", "", "low", "-x", "a b", "c:"}) CHECK(themes::read_index(index_of(theme(id)))->themes.empty());
  for (const char* f : {"../x.jpg", "x/library.jpg", ".library.jpg", "library.mp4", "Library.jpg"}) CHECK(themes::read_index(index_of(theme("ok", "", f)))->themes.empty());
  CHECK(themes::read_index(index_of(theme("ok", R"("colours":{"night":"red"},)")))->themes.empty());
  CHECK(!themes::read_index("nonsense"));
  CHECK(!themes::read_index(R"({"schema":2,"themes":[]})"));
}

TEST("themes: the ways between pages are the theme's own, and a bad one only costs itself") {
  auto way = [](const std::string& more, const std::string& from = "library", const std::string& to = "game", const std::string& name = "library-game.mp4") {
    return R"({"from":")" + from + R"(","to":")" + to + R"(","name":")" + name + R"(","size":7,"sha256":")" + kSum + "\"" + more + "}";
  };
  auto moves = [&](const std::string& list) { return themes::read_index(index_of(theme("ok", "\"moves\":[" + list + "],"))); };
  const auto x = moves(way(R"(,"grows":true,"leaving":[[1,0.5,0.5,0,0],[1.9,0.5,0.4,0,-0.2]],"covered":[1,0,1])") + "," + way("", "game", "library", "game-library.mp4"));
  CHECK_EQ(x->themes[0].moves.size(), (size_t)2);
  const auto* m = x->themes[0].move("library", "game");
  CHECK(m && m->grows && m->coming.empty());
  CHECK_EQ(x->themes[0].size(), (int64_t)24);
  CHECK(m->sound.name.empty());
  // Sounds: one for a page, one for a way.
  const std::string snd = R"("name":"library.m4a","size":3,"sha256":")" + kSum + "\"";
  const auto z = themes::read_index(index_of(theme("ok", R"("sounds":[{"place":"library",)" + snd + R"(},{"place":"library",)" + snd + R"(},{"place":"attic",)" + snd + R"(},7],"moves":[)" + way(R"(,"sound":{)" + snd + "}") + "," + way(R"(,"sound":{"name":"../x"})", "game", "library") + "],")));
  CHECK_EQ(z->themes[0].sounds.size(), (size_t)1);
  CHECK_EQ(z->themes[0].moves[0].sound.name, std::string("library.m4a"));
  CHECK_EQ(z->themes[0].moves.size(), (size_t)2);
  CHECK(z->themes[0].moves[1].sound.name.empty());  // the way is still there, without its sound
  CHECK_EQ(z->themes[0].size(), (int64_t)(10 + 3 + 7 + 3 + 7));
  CHECK(!x->themes[0].move("library", "crew"));  // none for that: it fades
  const auto half = themes::pose_at(m->leaving, 0.5f);
  CHECK(std::fabs(half.scale - 1.45f) < 1e-5 && std::fabs(half.dy + 0.1f) < 1e-5);
  CHECK_EQ(themes::pose_at(m->leaving, 7).scale, 1.9f);
  CHECK_EQ(themes::pose_at(m->coming, 0.3f).scale, 1.f);
  CHECK(std::fabs(themes::value_at(m->covered, 0.25f, 9) - 0.5f) < 1e-5);
  CHECK_EQ(themes::value_at({}, 0.25f, 9), 9.f);
  for (const std::string& bad : {way("", "library", "library"), way("", "library", "attic"), way("", "library", "game", "../x.mp4"), way(R"(,"leaving":[[1,2]])"), way(R"(,"leaving":[["a",0,0,0,0]])"),
                                 way(R"(,"coming":[[0,0,0,0,0]])"), way(R"(,"covered":[2])"), std::string("5")}) {
    const auto y = moves(bad);
    CHECK_EQ(y->themes.size(), (size_t)1);  // the theme is still there
    CHECK(y->themes[0].moves.empty());
  }
}

TEST("themes: colours go from one to the other") {
  themes::Colours a, b;
  a.night = 0x000000, b.night = 0xFF8040;
  CHECK_EQ(themes::mix(a, b, 0).night, 0x000000u);
  CHECK_EQ(themes::mix(a, b, 1).night, 0xFF8040u);
  CHECK_EQ(themes::mix(a, b, 0.5f).night, 0x804020u);
}

static look::Picture picture(int w, int h, const std::function<uint32_t(int, int)>& f) {
  look::Picture p;
  p.w = w, p.h = h;
  p.px.resize((size_t)w * h * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const uint32_t c = f(x, y);
      uint8_t* q = &p.px[((size_t)y * w + x) * 4];
      q[0] = (uint8_t)c, q[1] = (uint8_t)(c >> 8), q[2] = (uint8_t)(c >> 16), q[3] = 255;
    }
  return p;
}
static double apart(const look::Picture& a, const look::Picture& b) {
  double s = 0;
  for (size_t i = 0; i < a.px.size(); ++i) s += std::abs(a.px[i] - b.px[i]);
  return s / (double)a.px.size();
}

TEST("the change between themes: begins as the one, ends as the other, and never jumps") {
  // A bright spot at the top right on dark green, and a dark blue picture without any light.
  const auto a = picture(320, 200, [](int x, int y) { const int d = (x - 260) * (x - 260) + (y - 20) * (y - 20); return d < 1600 ? 0xFFF0C0u : 0x103018u; });
  const auto b = picture(320, 200, [](int, int y) { return y < 100 ? 0x0A2A4Au : 0x061828u; });
  const auto la = look::study(a), lb = look::study(b);
  CHECK(la.x > 0.7f && la.x < 0.95f);
  CHECK(la.y < 0.f);  // the light comes from above the picture
  CHECK(la.gain > 0.5f);
  CHECK(lb.gain < 0.3f);
  look::Change ch;
  look::Picture o, last;
  ch.frame(a, la, b, lb, 0, &o);
  CHECK(apart(o, a) < 1.5);
  last = o;
  double most = 0;
  for (int i = 1; i <= 57; ++i) {  // 1.9 seconds
    ch.frame(a, la, b, lb, look::eased(i / 30.0), &o);
    CHECK_EQ(o.px.size(), a.px.size());
    most = std::max(most, apart(o, last));
    last = o;
  }
  CHECK(apart(o, b) < 1.0);
  CHECK(most < 9);  // of 255, from one picture to the next
  // Between two pictures of another size there's nothing to change: the new one, at once.
  ch.frame(picture(10, 10, [](int, int) { return 0u; }), la, b, lb, 0.5f, &o);
  CHECK(apart(o, b) == 0);
  // The smallest pictures don't trip it.
  const auto t1 = picture(2, 2, [](int, int) { return 0xFFFFFFu; }), t2 = picture(2, 2, [](int, int) { return 0u; });
  ch.frame(t1, look::study(t1), t2, look::study(t2), 0.5f, &o);
  CHECK_EQ(o.w, 2);
  CHECK(look::study({}).gain == 0);
}

TEST("themes: the ones in this folder are whole") {
  namespace fs = std::filesystem;
  for (fs::path root : {fs::path("themes"), fs::path(__FILE__).parent_path().parent_path() / "themes"}) {
    std::error_code ec;
    if (!fs::exists(root / "index.json", ec)) continue;
    const auto x = themes::read_index(read_file(root / "index.json").value_or(""));
    CHECK(x.has_value());
    CHECK(x->themes.size() >= 2);
    CHECK_EQ(x->themes[0].id, std::string("forest"));  // the one that's picked from the start
    for (auto& t : x->themes)
      for (auto& f : t.files) CHECK_EQ((int64_t)fs::file_size(root / t.id / f.name, ec), f.size);
    for (auto& t : x->themes)
      for (auto& m : t.moves) CHECK_EQ((int64_t)fs::file_size(root / t.id / m.file.name, ec), m.file.size);
    return;
  }
}
