#pragma once
#include <windows.h>
#include <optional>
#include <string>
#include "gl/config.h"

namespace gl {

struct OtherGame {
  DWORD pid = 0;
  HWND hwnd = nullptr;
  std::string exe;    // "FSD-Win64-Shipping.exe"
  std::string name;   // "Deep Rock Galactic"
};

// The foreground window, if it looks like a game without a game pack:
// full-screen or borderless on its monitor, drawing with Direct3D, Vulkan or
// OpenGL, and not a browser, launcher, video player or anything on the
// user's "never record" list. Game-pack games are left to their own entry.
std::optional<OtherGame> foreground_game(const Config& cfg);

}  // namespace gl
