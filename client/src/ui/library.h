#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "crew_hub.h"
#include "gl/session.h"
#include "ui/canvas.h"
#include "ui/crew_view.h"
#include "ui/player.h"

namespace gl::ui {

struct LibraryStatus {
  std::wstring recording;   // "Recording League of Legends · 12:03" or "Watching for games"
  std::wstring server;      // "Server: in sync (build 57)" / "Server: not set up"
  bool server_mismatch = false;
  bool is_recording = false;
  bool update_ready = false;  // shows "Restart to update"
};

// The Library, drawn with Direct2D:
//   Home   one tile per game, pictured with a frame from your latest match
//   Game   your stats for that game and a grid of matches
//   Match  built-in player, timeline of markers and highlights, frames, stats,
//          friends' views of the same match
// The Crew and Settings pages are child windows shown below the header.
class LibraryWindow {
 public:
  std::function<void()> on_settings;   // the Settings button
  std::function<void()> on_update;     // "Restart to update"

  void create(HINSTANCE inst, const std::wstring& recordings_dir, const std::wstring& build_text);
  void show();
  void refresh();                      // rescan session folders, keep the page if it still exists
  void set_status(const LibraryStatus& s);
  void set_storage_cap(int gb) { cap_gb_ = gb; }
  void set_recordings_dir(const std::wstring& dir);
  void set_archive_dir(const std::wstring& dir) { archive_ = dir; }  // matches in here are shown too; empty = none
  void set_mic_mono(bool on) { mic_mono_ = on; }  // fold the mic to mono when mixing exports
  void open_match(const std::string& session_id);  // jump straight to a match
  void show_game(const std::string& game_id);
  void show_crew(CrewView::Page p = CrewView::Page::Crew);
  // Settings live inside this window: `view` is the settings child window, shown
  // below the header when the Settings page is open.
  void set_settings_view(HWND view) { settings_view_ = view; }
  void show_settings_page();
  void close_settings_page();
  // What's known about the crew, and the page that shows it.
  void set_crew(CrewHub* hub, CrewView* view);
  void show_clip_editor() { start_clip_mode(); tab_ = 1; InvalidateRect(hwnd_, nullptr, FALSE); }
  void point_at_timeline(float part);  // for test pictures: the mouse at 0..1 of the timeline, below 0 away from it
  HWND hwnd() const { return hwnd_; }

  // Stops playback, e.g. when a game starts.
  void stop_playback();

 private:
  enum class Page { Home, Game, Match, Crew, Settings };
  struct Angle {           // a friend's view of the open match
    int video = -1;        // into the crew's videos
    std::wstring name;
    int64_t offset_ms = 0; // their video time + offset = this match's time
    bool cached = false;
  };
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
  void place_child();                  // the Crew or Settings page, below the header
  void watch(const CrewVideo& v);
  void share_clip(int clip);
  std::wstring share_state(const nlohmann::json& clip) const;  // "Shared", "Sending…" or nothing
  void paint_header();
  void paint_home();
  void paint_game();
  void paint_match();
  void paint_timeline(D2D1_RECT_F r, const Entry& e);
  void paint_moments(D2D1_RECT_F r, const Entry& e);
  void download_video(int video, bool then_play);
  void ask_full_quality();
  std::vector<Angle> angles() const;
  int64_t pos_ms() const;  // the playhead in this match's time, whichever view is playing
  std::wstring game_title(const std::string& game_id) const;
  void choose_audio(D2D1_RECT_F at);
  void ensure_export_defaults();
  void click(float x, float y);
  void go(Page p);
  void scroll(float dy);
  const Group* group() const;
  const Entry* match() const;
  int match_index() const;
  void play_from(int64_t ms);
  void place_player();
  void delete_match();
  void export_clip(int64_t start_ms, int64_t end_ms, const std::string& label, int highlight);
  void start_clip_mode();
  int64_t time_at(float x) const;
  void toast(const std::wstring& t);
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  HWND settings_view_ = nullptr;
  Page before_settings_ = Page::Home;
  Canvas cv_;
  VideoPlayer player_;
  std::wstring root_, archive_, build_;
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
  float moments_scroll_ = 0, moments_content_h_ = 0;
  bool moments_user_scrolled_ = false;
  D2D1_RECT_F moments_box_{};
  D2D1_RECT_F markers_box_{}, timeline_{}, video_{};
  int64_t timeline_ms_ = 0;
  float mouse_x_ = -1, mouse_y_ = -1;
  int hover_id_ = 0, hover_arg_ = 0;
  bool tracking_ = false;
  // Clip editor
  bool clip_mode_ = false;
  int64_t clip_in_ = 0, clip_out_ = 0;
  int drag_ = 0;               // 1 = in handle, 2 = out handle
  int tab_ = 0;                // right column: 0 markers, 1 highlights & clips
  std::atomic<int> exporting_{0};
  // Audio: which track plays, and what a saved clip gets.
  int audio_ = 0;
  bool mic_mono_ = false;
  bool export_mixed_ = true;
  std::vector<bool> export_sel_;  // per audio track, for the mixed track
  std::string export_for_;        // match the export choice belongs to
  D2D1_RECT_F audio_btn_{};
  // Crew
  CrewHub* hub_ = nullptr;
  CrewView* crew_view_ = nullptr;
  const CrewData& crew() const;
  std::string angle_id_;   // upload id of the friend's view playing, empty = yours
  std::wstring toast_;
  DWORD toast_until_ = 0;
};

}  // namespace gl::ui
