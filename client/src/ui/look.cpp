#include "ui/look.h"
#include "ui/ambience.h"
#include "ui/backdrop.h"
#include "ui/gfx.h"
#include <cstdlib>
#include <utility>

namespace gl::ui {

static Palette g_palette;
const Palette& palette() { return g_palette; }
void set_palette(const Palette& p) { g_palette = p; }

static UINT32 half(UINT32 a, UINT32 b) { return ((a >> 1) & 0x7F7F7F) + ((b >> 1) & 0x7F7F7F); }

static bool near_to(UINT32 a, UINT32 b) {
  int d = 0;
  for (int s = 0; s <= 16; s += 8) d += abs((int)((a >> s) & 255) - (int)((b >> s) & 255));
  return d < 150;
}

UINT32 themed(UINT32 c, Paint what) {
  if (!g_palette.glass) return c;
  const auto& p = g_palette.c;
  switch (c) {
    case kNight: return p.night;
    case kPanel: return p.panel;
    case kPanel2: return p.panel2;
    case kText: return p.text;
    case kMuted: case 0x8F8AB0: return p.muted;
    case kCyan: return what == Paint::Gradient ? p.from : p.accent;
    case kViolet: return what == Paint::Gradient ? p.to : what == Paint::Text ? p.accent2 : c;  // as a marker it means "highlight"
    case 0x2A2550: case 0x2A1F4F: return half(p.edge, p.panel2);  // a box under the mouse
    case 0x221D45: return half(p.panel2, half(p.edge, p.panel2));
    case 0x17364A: return half(half(p.accent, p.night), p.night);  // chosen
    case 0x0A0818: return p.well;
    case 0x4A4372: return p.notch;
    case 0x8BEBFA: return half(p.accent, 0xFFFFFF);
    case 0x9BE564: return near_to(p.accent, c) ? 0x5FE0D0 : c;  // a friend's colour mustn't look like yours
    case 0x7FD6FF: return near_to(p.accent, c) ? 0x9DB4FF : c;
    default: return c;
  }
}

float solid(UINT32 c) {
  switch (c) {
    case kNight: return 0.62f;
    case kPanel: return 0.80f;
    case kPanel2: return 0.86f;
    case 0x2A2550: case 0x2A1F4F: case 0x221D45: case 0x17364A: return 0.92f;
    default: return 0;
  }
}

static COLORREF cr(UINT32 c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }
COLORREF box_colour() { return cr(themed(kPanel2, Paint::Fill)); }
COLORREF box_text() { return cr(themed(kText)); }
HBRUSH box_brush() {
  static HBRUSH b = nullptr;
  static COLORREF was = CLR_INVALID;
  if (const COLORREF c = box_colour(); !b || c != was) {
    if (b) DeleteObject(b);
    b = CreateSolidBrush(was = c);
  }
  return b;
}

static Wear g_worn;
static themes::Colours g_from;
static bool g_picking = false, g_on_the_way = false;

static bool needs_picture() { return g_picking || g_on_the_way || g_worn.id != "low"; }

void wear(const Wear& w, bool with_light) {
  const bool had = g_palette.glass;
  g_from = had ? g_palette.c : themes::Colours{};
  g_worn = w;
  g_on_the_way = with_light;
  ambience().wear(w.folder, w.sounds, with_light ? 1.9 : 0.6);
  backdrop().show(w.id == "low" ? std::filesystem::path{} : w.folder, w.c.night, with_light);
  g_palette.glass = needs_picture();
  if (!with_light) g_palette.c = w.c;
}
const Wear& worn() { return g_worn; }
void worn_more(std::vector<themes::Move> m, std::vector<themes::Sound> s) {
  g_worn.moves = std::move(m);
  g_worn.sounds = std::move(s);
  ambience().wear(g_worn.folder, g_worn.sounds, 1.5);
}

void picking_look(bool on) {
  g_picking = on;
  backdrop().lit(on);
  g_palette.glass = needs_picture();
}

bool look_moves() {
  static Palette seen;  // what everything was drawn in the last time this was asked
  if (g_on_the_way) {
    const auto v = backdrop().view();
    if (v.changing) g_palette.c = themes::mix(g_from, g_worn.c, v.through);
    else if (!backdrop().changing() && v.sharp) {
      g_palette.c = g_worn.c;
      g_on_the_way = false;
    }
  }
  g_palette.glass = needs_picture();
  const Palette was = std::exchange(seen, g_palette);
  return was.glass != seen.glass || was.c.night != seen.c.night || was.c.text != seen.c.text || was.c.accent != seen.c.accent || was.c.panel != seen.c.panel;
}

}  // namespace gl::ui
