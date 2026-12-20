#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/session.h"
#include "ui/canvas.h"
#include "ui/player.h"

namespace gl::ui {

struct LibraryStatus {
  std::wstring recording;   // "Recording League of Legends · 12:03" or "Watching for games"
  std::wstring server;      // "Server: in sync (build 57)" / "Server: not set up"
  bool server_mismatch = false;
  bool is_recording = false;
};

// The Library, drawn with Direct2D:
//   Home   one tile per game, pictured with a frame from your latest match
//   Game   your stats for that game and a grid of matches
//   Match  built-in player, timeline of markers and highlights, frames, stats
class LibraryWindow {
 public:
  std::function<void()> on_settings;   // the Settings button
  std::function<void()> on_crew;       // the Crew button (friend server)

  void create(HINSTANCE inst, const std::wstring& recordings_dir, const std::wstring& build_text);
  void show();
  void refresh();                      // rescan session folders, keep the page if it still exists
  void set_status(const LibraryStatus& s);
  void set_storage_cap(int gb) { cap_gb_ = gb; }
  void set_recordings_dir(const std::wstring& dir);
  void open_match(const std::string& session_id);  // jump straight to a match
  void show_game(const std::string& game_id);
  HWND hwnd() const { return hwnd_; }

  // Stops playback, e.g. when a game starts.
  void stop_playback();

 private:
  enum class Page { Home, Game, Match };
  struct Entry {
    std::wstring folder;
    Session s;
    uint64_t bytes = 0;
    nlohmann::json stats;  // League: champion, kills, ... (may be empty)
  };
  struct Group {
    std::string id;
    std::wstring name;
    std::vector<int> idx;  // into entries_, newest first
    int64_t total_ms = 0;
  };

  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void paint();
  void paint_header();
  void paint_home();
  void paint_game();
  void paint_match();
  void paint_timeline(D2D1_RECT_F r, const Entry& e);
  void click(float x, float y);
  void go(Page p);
  void scroll(float dy);
  const Group* group() const;
  const Entry* match() const;
  int match_index() const;
  void play_from(int64_t ms);
  void place_player();
  void delete_match();
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  Canvas cv_;
  VideoPlayer player_;
  std::wstring root_, build_;
  LibraryStatus status_;
  int cap_gb_ = 100;

  std::vector<Entry> entries_;
  std::vector<Group> groups_;
  uint64_t total_bytes_ = 0;

  Page page_ = Page::Home;
  std::string game_id_;
  std::string match_id_;
  float scroll_ = 0, content_h_ = 0, view_h_ = 0;
  float marker_scroll_ = 0, marker_content_h_ = 0;
  D2D1_RECT_F markers_box_{}, timeline_{}, video_{};
  int64_t timeline_ms_ = 0;
  float mouse_x_ = -1, mouse_y_ = -1;
  int hover_id_ = 0, hover_arg_ = 0;
  bool tracking_ = false;
};

}  // namespace gl::ui
