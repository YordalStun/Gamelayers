#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// themes/index.json in our repository: every theme there is, made by tools/make-theme-index.py. A theme is only data:
// colours, pictures and short videos. The app needs no update for a new one.
namespace gl::themes {

struct Colours {
  uint32_t night = 0x0D0B1C, panel = 0x15122B, panel2 = 0x1C1836;  // behind everything, boxes, boxes on boxes
  uint32_t text = 0xECEAF6, muted = 0x9C97B8;
  uint32_t accent = 0x22D3EE, accent2 = 0xA855F7;                  // what's chosen, and its partner
  uint32_t from = 0x22D3EE, to = 0xA855F7;                         // the main buttons, left to right
  uint32_t edge = 0x2A2550, well = 0x0A0818, notch = 0x4A4372;     // under the mouse, sunk in, small marks
};

struct File {
  std::string name, sha256;
  int64_t size = 0;
};

// How a theme goes from one place to another. Its video shows the theme on the way, as if the pages were empty, with two masks
// under it (a third of its height): where the page you leave shows, and where the new one does. The app puts its real pages in
// there, so whatever passes in front of them in the video really does. A theme brings its own ones, as many as it likes;
// where it has none, the picture fades.
struct Pose {                   // a page on its way: made larger around a point, and moved. In parts of the window
  float scale = 1, x = 0.5f, y = 0.5f, dx = 0, dy = 0;
};
struct Move {
  std::string from, to;         // two of kPlaces
  File file;
  File sound;                   // what you hear on the way; without a name: nothing
  bool grows = false;           // what you clicked flies over and becomes the top of the new page (and back)
  std::vector<Pose> leaving, coming;  // spread evenly over the video; empty: it stands still
  std::vector<float> covered;   // how much of the picture has a page over it, 0..1
};
Pose pose_at(const std::vector<Pose>& p, float t);  // t: 0..1 of the way
float value_at(const std::vector<float>& v, float t, float without);

// What a page sounds like, round and round: birds, a stream, a fire. The last second is melted into the first.
struct Sound {
  std::string place;            // one of kPlaces
  File file;
};

struct Theme {
  std::string id, name, line;   // "forest", "Forest", "Morning light between the trees"
  int version = 0, min_build = 0;
  Colours colours;
  std::vector<File> files;
  std::vector<Move> moves;
  std::vector<Sound> sounds;
  int64_t size() const;
  const Move* move(std::string_view from, std::string_view to) const { for (auto& m : moves) if (m.from == from && m.to == to) return &m; return nullptr; }
  const File* file(std::string_view name) const { for (auto& f : files) if (f.name == name) return &f; return nullptr; }
};

struct Index {
  int serial = 0;               // goes up with every change: the newest of two lists
  std::vector<Theme> themes;    // in the order they're shown
};
std::optional<Index> read_index(std::string_view text);  // themes it can't read are left out

// The five places every theme has a background for: <place>.mp4 (moving) and <place>.jpg (standing still).
inline constexpr std::array<const char*, 5> kPlaces = {"library", "game", "match", "crew", "settings"};

Colours mix(const Colours& a, const Colours& b, float t);  // on the way from one to the other

}  // namespace gl::themes
