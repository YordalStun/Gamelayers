#pragma once
#include <windows.h>
#include <d2d1.h>
#include <functional>
#include <string>

namespace gl::ui {

// The splash: a tape drops in, with one line of text and a line filling up below.
// The app shows it for a moment when it opens. The small setup (client/setup) shows the same one
// while it gets everything and installs it.
struct SplashView {
  float t = 0;               // seconds since it opened
  std::wstring line;         // the version, or what's happening
  float progress = 0;        // 0..1
  bool working = false;      // light runs along the line, so a slow moment doesn't look stuck
  std::wstring trouble;      // what went wrong: shown instead of the line, with two buttons
  bool can_close = false;    // the cross in the corner
  int hover = 0;             // the button under the mouse
  const void* film = nullptr;  // a picture of the film behind it, kFilmW x kFilmH (BGRA). Without: the tape is drawn
};
enum SplashButton { SPLASH_NONE = 0, SPLASH_CLOSE, SPLASH_AGAIN };

constexpr int kSplashW = 440, kSplashH = 280, kFilmW = 880, kFilmH = 560;
void draw_splash(ID2D1RenderTarget* rt, const SplashView& v, float scale = 1);
int splash_button_at(const SplashView& v, float x, float y);  // in the splash's own 440 x 280 units
float splash_scale();  // for the main screen, so it's the same size on a 4K one

// The film's picture for a moment in seconds, or null.
using SplashFilm = std::function<const void*(float t)>;

// Startup splash of the app. Closes itself.
void show_splash(HINSTANCE inst, const std::wstring& build_text, SplashFilm film = {}, int duration_ms = 1800);

}  // namespace gl::ui
