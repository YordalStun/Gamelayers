#pragma once
#include <windows.h>
#include <string>

namespace gl::ui {

// Startup splash: logo animation, name, build number. Closes itself.
void show_splash(HINSTANCE inst, const std::wstring& build_text, int duration_ms = 1800);

// The in-game "marked" badge: a small click-through pill at the top of the
// game's screen that fades out after ~3 s, plus a short chime (the chime
// covers exclusive fullscreen, where no window can show on top).
class Badge {
 public:
  void init(HINSTANCE inst);
  void show(HWND game, const std::wstring& title, const std::wstring& detail, bool sound, bool highlight);
  void play_chime(bool highlight);
 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  void redraw();
  HWND hwnd_ = nullptr;
  std::wstring title_, detail_;
  bool highlight_ = false;
  int x_ = 0, y_ = 0, w_ = 0, h_ = 0;
  DWORD shown_at_ = 0;
};

}  // namespace gl::ui
