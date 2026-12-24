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

struct Theme {
  std::string id, name, line;   // "forest", "Forest", "Morning light between the trees"
  int version = 0, min_build = 0;
  Colours colours;
  std::vector<File> files;
  int64_t size() const { int64_t n = 0; for (auto& f : files) n += f.size; return n; }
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
