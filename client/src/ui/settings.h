#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>
#include "gl/benchmark.h"
#include "gl/config.h"
#include "ui/canvas.h"

namespace gl::ui {

// The "Find my best quality" card: asks first, then shows the test and its result.
struct BenchView {
  enum State { Idle, Ask, Running, Done } state = Idle;
  double done = 0;       // 0..1 while it runs
  std::wstring text;     // what it's doing
  BenchResult result;    // when Done, or the last saved one when Idle
};

// Settings, drawn like the Library. Every change is saved at once and
// handed to the app through on_changed (no Save button to forget).
class SettingsWindow {
 public:
  std::function<void(const Config&)> on_changed;
  std::function<void()> on_open_crew;      // the Crew page: connecting, your name, password, PCs
  std::function<void()> on_selftest;       // run the self-test, show the result
  std::function<void()> on_first_setup;
  std::function<void()> on_theme;      // "Change theme"
  void set_theme_text(const std::wstring& t) { if (theme_text_ != t) { theme_text_ = t; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); } }    // go through the first setup again
  std::function<void()> on_update;         // look for a new version, or restart into the one that's ready

  std::function<void()> on_bench_start;    // the user said yes to the PC test
  std::function<void()> on_bench_stop;

  std::function<void()> on_close;          // Esc, when shown inside the Library
  // parent: show inside that window (the Library) rather than as a window of its own.
  void create(HINSTANCE inst, const std::wstring& build_text, HWND parent = nullptr);
  void show(const Config& cfg, int page = 0);
  void set_server_text(const std::wstring& s, bool configured);
  void set_update(const std::wstring& text, bool ready, bool busy);  // About: what's known about new versions
  void set_cfg(const Config& c) { cfg_ = c; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  void set_bench(const BenchView& v) { bench_ = v; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  HWND hwnd() const { return hwnd_; }
  void picture_moved() { cv_.picture_soon(); }  // the theme's picture behind it is another one

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void paint();
  void click(float x, float y);
  void changed();
  void dropdown(int key, D2D1_RECT_F at);
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  bool child_ = false;
  Canvas cv_;
  Config cfg_;
  std::wstring build_, server_text_, update_text_, theme_text_;
  bool update_ready_ = false, update_busy_ = false;
  bool server_configured_ = false;
  int page_ = 0;
  bool advanced_ = false;  // Recording: the Advanced encoding section is open
  int capturing_ = 0;    // hotkey key being recorded, 0 = none
  int hover_id_ = 0, hover_arg_ = 0;
  bool loud_held_ = false;               // the volume is being dragged
  D2D1_RECT_F loud_at_{};                // its line
  void loud_to(float x);
  float mouse_x_ = -1, mouse_y_ = -1, scroll_ = 0, content_h_ = 0;
  bool tracking_ = false;
  std::wstring saved_note_;
  BenchView bench_;
  struct Mic { std::wstring id, name; };
  std::vector<Mic> mics_;
};

// Start with Windows: the per-user Run key.
bool set_start_with_windows(bool on, std::string* err = nullptr);
bool starts_with_windows();
void adopt_old_start_entry();  // "Game Layers" in the Run key (up to build 104) becomes this app
// The Windows folder picker; empty if cancelled.
std::wstring choose_folder(HWND owner, const std::wstring& start);
std::wstring choose_clip_folder(HWND owner, const std::wstring& start);

}  // namespace gl::ui
