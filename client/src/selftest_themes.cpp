// The themes in the self-test: from the folder on GitHub to a moving picture behind the pages.
#include "selftest_themes.h"
#include <windows.h>
#include <cmath>
#include <format>
#include "gl/util.h"
#include "theme_store.h"
#include "thumbs.h"
#include "ui/ambience.h"
#include "ui/backdrop.h"
#include "ui/gfx.h"
#include "ui/look.h"

namespace gl {
namespace fs = std::filesystem;

void check_themes(const fs::path& where, const std::function<void(bool, const std::string&, bool)>& check) {
  std::error_code ec;
  fs::remove_all(where, ec);
  auto wait = [](int ms, const std::function<bool()>& done) {
    const int64_t end = steady_ms() + ms;
    while (!done() && steady_ms() < end) Sleep(20);
    return done();
  };

  // Two made-up themes with only the one picture every theme needs.
  for (const wchar_t* name : {L"a", L"b"}) {
    fs::create_directories(where / name, ec);
    const int w = 320, h = 180, stride = w * 3;
    std::vector<uint8_t> px((size_t)stride * h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        uint8_t* q = &px[(size_t)y * stride + x * 3];
        const bool light = name[0] == L'a' && (x - 250) * (x - 250) + (y - 20) * (y - 20) < 900;
        q[0] = light ? 200 : name[0] == L'a' ? 20 : 90, q[1] = light ? 240 : 50, q[2] = light ? 255 : 10;
      }
    save_jpeg_bgr(where / name / L"library.jpg", px.data(), w, h, stride);
  }
  auto& back = ui::backdrop();
  back.start(nullptr, 0);
  back.shape(1200, 800);
  themes::Colours blue;
  blue.night = 0x031020, blue.accent = 0x40E0FF;
  ui::wear({"a", where / L"a", {}, {}, {}}, false);
  const bool first = wait(5000, [&] { ui::look_moves(); const auto v = back.view(); return v.sharp && v.through >= 1 && v.sharp->px[2] < 60; });
  check(first && ui::palette().glass, "themes: the picture comes behind the pages", true);
  ui::wear({"b", where / L"b", blue, {}, {}}, true);
  int steps = 0;
  unsigned long long last = 0;
  const int64_t t0 = steady_ms();
  const bool through = wait(15000, [&] {
    ui::look_moves();
    const auto v = back.view();
    if (v.changing && v.id != last) ++steps, last = v.id;
    return steps > 3 && !back.changing() && !v.changing && ui::palette().c.night == blue.night;
  });
  check(through, std::format("themes: from one to the other through the light, {} pictures in {} ms", steps, steady_ms() - t0), true);
  ui::wear({}, false);
  wait(2000, [&] { ui::look_moves(); return !ui::palette().glass; });
  check(!ui::palette().glass && ui::themed(ui::kNight) == ui::kNight, "themes: low performance is the app's own look, nothing behind it", true);

  // The real ones.
  ThemeStore store(where / L"themes");
  store.start(nullptr, 0);
  store.look(true);
  const bool list = wait(30000, [&] { const auto l = store.list(); return l.size() >= 2 && l[0].shows; });
  check(list, std::format("themes: the list from GitHub ({} themes{})", store.list().size(), store.error().empty() ? "" : ": " + store.error()), false);
  if (list) {
    const std::string id = store.list().front().id;
    store.get(id);
    const bool whole = wait(60000, [&] { const auto i = store.item(id); return i && !i->busy && (i->whole || !i->error.empty()); }) && store.item(id)->whole;
    const auto t = store.item(id);
    check(whole, std::format("themes: {} downloads{}", t->name, t->error.empty() ? "" : ": " + t->error), false);
    if (whole && fs::exists(t->folder / L"library.mp4", ec)) {
      ui::wear({id, t->folder, t->colours, t->moves, t->sounds}, false);
      back.move(true);
      unsigned long long from = 0;
      wait(8000, [&] { ui::look_moves(); const auto v = back.view(); if (v.sharp && v.through >= 1 && !from) from = v.id; return from && v.id > from + 15; });
      const bool moves = from && back.view().id > from + 15;
      back.move(false);
      Sleep(200);
      const auto still = back.view().id;
      Sleep(400);
      check(moves && back.view().id == still, "themes: its picture moves, and stands still when it's told to", true);
      ui::wear({}, false);
      wait(1000, [&] { ui::look_moves(); return !ui::palette().glass; });
    }
  }
  // What a page sounds like. Mixed here instead of by the speakers: most test machines have none.
  if (list) {
    const auto t = store.item(store.list().front().id);
    if (t->sounds.empty()) check(false, "themes: this theme's sounds aren't here yet", false);
    else {
      ui::Ambience a;
      a.start(where);
      a.set(true, 70);
      a.wear(t->folder, t->sounds, 0.2);
      std::vector<float> out(4800 * 2);
      auto loud = [&](int tenths) {
        double e = 0;
        for (int i = 0; i < tenths; ++i) {
          a.player().mix(out.data(), 4800);
          for (float v : out) e += v * v;
        }
        return std::sqrt(e / (9600.0 * tenths));
      };
      a.audible(true);
      a.go(0, 0.2);
      double page = 0;
      wait(8000, [&] { return (page = loud(3)) > 0.002; });
      a.go(3, 0.2);
      double other = 0;
      wait(4000, [&] { loud(3); return (other = loud(10)) > 0.002; });
      a.audible(false);
      loud(4);
      const double off = loud(3);
      a.audible(true);
      a.set(false, 70);
      loud(4);
      const double never = loud(3);
      a.set(true, 100);
      const double on = (loud(4), loud(5));
      a.stop();
      check(page > 0.002 && page < 0.2 && other > 0.002, std::format("themes: every page has its sound ({:.4f}, {:.4f})", page, other), true);
      check(off == 0 && never == 0 && on > other, std::format("themes: silent when the window isn't used or sounds are off, louder when turned up ({:.4f})", on), true);
    }
  }
  store.stop();
  back.stop();
  fs::remove_all(where, ec);
}

}  // namespace gl
