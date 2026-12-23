#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include "gl/config.h"
#include "ui/canvas.h"

namespace gl::ui {

// First run: what Game Layers does, the few choices that matter, and the
// Crew Clips server. Three steps; closing the window counts as "skip".
class WelcomeWindow {
 public:
  std::function<void(const Config&)> on_finish;  // welcome_done is set
  std::function<void()> on_connect;       // "Connect with your crew": finishes the walkthrough first

  void create(HINSTANCE inst, const std::wstring& build_text);
  void show(const Config& cfg, int step = 0);
  void set_server_text(const std::wstring& s, bool configured);
  HWND hwnd() const { return hwnd_; }

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void paint();
  void click(float x, float y);
  void finish();
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  Canvas cv_;
  Config cfg_;
  std::wstring build_, server_text_;
  bool server_configured_ = false;
  bool finished_ = true;
  int step_ = 0;
  int hover_id_ = 0, hover_arg_ = 0;
  bool tracking_ = false;
};

}  // namespace gl::ui
