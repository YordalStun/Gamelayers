#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "gl/session.h"

namespace gl::ui {

struct LibraryStatus {
  std::wstring recording;   // "Recording League of Legends · 12:03" or "Watching for games"
  std::wstring server;      // "Server: in sync (build 57)" / "Server: not set up"
  bool server_mismatch = false;
};

// The Library: past sessions, their markers, and the build number.
class LibraryWindow {
 public:
  void create(HINSTANCE inst, const std::wstring& recordings_dir, const std::wstring& build_text);
  void show();
  void refresh();                     // rescan session folders
  void set_status(const LibraryStatus& s);
  HWND hwnd() const { return hwnd_; }

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void layout();
  void paint();
  void fill_markers();
  void play_selected();
  std::wstring selected_folder() const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr, list_ = nullptr, markers_ = nullptr;
  HWND btn_play_ = nullptr, btn_folder_ = nullptr, btn_root_ = nullptr, btn_refresh_ = nullptr;
  std::wstring root_, build_;
  LibraryStatus status_;
  struct Row { std::wstring folder; Session s; uint64_t bytes = 0; };
  std::vector<Row> rows_;
  HFONT font_ = nullptr;
  HBRUSH bg_ = nullptr;
};

}  // namespace gl::ui
