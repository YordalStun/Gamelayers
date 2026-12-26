#pragma once
#include <windows.h>
#include <functional>
#include <optional>
#include <string>
#include "gl/config.h"

namespace gl {

struct OtherGame {
  DWORD pid = 0;
  HWND hwnd = nullptr;
  std::string exe;    // "FSD-Win64-Shipping.exe"
  std::string name;   // "Deep Rock Galactic": Steam's own name for it, or the best the exe knows
  std::wstring path;  // of its exe
  std::string title;  // of its window
  std::string id;     // folder and Library group, from the exe alone, so it stays the same
};

// The foreground window, if it looks like a game without a game pack:
// full-screen or borderless on its monitor, drawing with Direct3D, Vulkan or
// OpenGL, and not an ordinary app window, a browser, launcher, video player or anything on the
// user's "never record" list. Games of the built-in packs are left to their own entry.
// known: there's a downloaded pack for this program (its exe, window title and Steam's name for it):
// then it's a game for sure, in a window too.
using KnownFn = std::function<bool(const std::string& exe, const std::string& title, const std::string& name)>;
std::optional<OtherGame> foreground_game(const Config& cfg, const KnownFn& known = {});
std::wstring exe_path_of(DWORD pid);  // "" if Windows won't say

}  // namespace gl
