#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include "gl/themes.h"

namespace gl::ui {

// The colours in use. The screens are drawn in the app's own colours (kNight, kPanel, kCyan...); with a theme, the
// canvas swaps each of them for the theme's, and boxes let its picture through a little.
struct Palette {
  bool glass = false;       // a theme with a picture behind the pages; without: exactly the app's own look
  themes::Colours c;
};
const Palette& palette();
void set_palette(const Palette& p);

enum class Paint { Fill, Line, Text, Dot, Gradient };  // what it's for: the meaning of a marker's colour stays
UINT32 themed(UINT32 c, Paint what = Paint::Text);
// How much of a box is solid, 0 if this colour isn't a box's. Boxes don't show what's under them, only the picture.
float solid(UINT32 c);

HBRUSH box_brush();         // for Windows' own text boxes: the colour of a box, in the theme
COLORREF box_colour();
COLORREF box_text();

// What the app wears now. "low": its own look, nothing behind the pages.
struct Wear {
  std::string id = "low";
  std::filesystem::path folder;   // the theme's pictures
  themes::Colours c;
  std::vector<themes::Move> moves;  // the ways between its pages that are here
  std::vector<themes::Sound> sounds;
};
void wear(const Wear& w, bool with_light);
const Wear& worn();
void worn_more(std::vector<themes::Move> m, std::vector<themes::Sound> s);  // more of them are here now
void picking_look(bool on);       // the picker is open: also the app's own look has something to show then
// Call it when the backdrop has something new. True: the colours changed too, so everything has to be drawn again.
bool look_moves();

}  // namespace gl::ui
