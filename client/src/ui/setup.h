#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "app_sound.h"
#include "crew_hub.h"
#include "gl/config.h"
#include "gl/first_setup.h"
#include "server_link.h"
#include "ui/canvas.h"
#include "ui/edit_line.h"
#include "ui/film_strip.h"
#include "ui/settings.h"
#include "ui/stage.h"

namespace gl::ui {

// The first setup: a walk through the forest that asks for what matters. Recommended tests the PC
// (after asking) and suggests the settings; Custom lets you pick. Then folders, space, starting with
// the PC, and joining a crew by the fire in the hut. Closing it at any point keeps what was chosen so far.
class SetupWindow {
 public:
  enum class Page { Welcome, Ask, Run, Result, Change, Quality, Old, Folders, Space, Start, Crew, Invite, Account, In };

  std::function<void(const Config&)> on_finish;      // welcome_done is set; the Library should be there, behind this window
  std::function<void(const Config&)> on_test_start;  // the user said yes to the PC test
  std::function<void()> on_test_stop;
  std::function<void()> on_joined;                   // this PC is part of a crew now

  ~SetupWindow();
  // media: the folder with the film and its sounds. Without it the screens stand on a plain background.
  void create(HINSTANCE inst, const std::wstring& title, const fs::path& media);
  void show(const Config& cfg);
  void set_hub(CrewHub* hub) { hub_ = hub; }
  void set_bench(const BenchView& v);
  void set_crew(const std::wstring& name) { crew_name_ = name; }  // already in one; "" = not
  void set_in_game(bool on);
  HWND hwnd() const { return hwnd_; }
  bool open() const { return hwnd_ && IsWindowVisible(hwnd_); }
  bool in_the_way() const { return open() && !finished_; }  // false while it only fades out in front of the Library

  // For the screenshots: a page as it looks when everything has come to rest.
  bool shoot(Page p, const fs::path& png, const Config& cfg, const BenchView& bench, const JoinInfo& info);
  // For the click-through test: plays the walk there first, takes a picture `at` seconds into it.
  bool shoot_walk(Page from, Page to, double at, const fs::path& png);
  // And goes through it with real clicks: on each of these pages, that button. Everything plays at its own speed.
  // What was chosen comes out through on_finish. false: it got stuck, *said tells where.
  struct Press { Page on; std::string button; };
  bool click_through(const Config& cfg, const std::vector<Press>& presses, std::string* said);

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  bool start_stage();
  void stop_stage();
  void frame();                       // one step of everything that moves; draws when something changed
  void paint(const fs::path& png = {});
  void paint_page();                  // the current page, on its layer
  void go(Page p, bool back = false);
  void set_page(Page p);
  void prepare_ahead();
  void press(int id);
  void primary();                     // Enter
  void go_back();
  void finish(bool dissolve);
  void close_now();
  void use_settings();
  void find_folders();
  void pick(bool archive);
  void clamp_space();
  void check_invite();
  void send_join();
  void fail(const std::wstring& why, int field);
  void tap();
  int stop_of(Page p) const;
  double now() const;

  // Drawing, in the drafts' own 1280 x 768 numbers.
  struct Place { float x = 0, y = 0, s = 1; };        // where those numbers sit in the window
  Place place(Page p) const;
  void title(const std::wstring& s, float y, float size, float a = 1);
  void sub(const std::wstring& s, float y, float size, UINT32 c = 0xE3E1EE);
  void shadowed(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT al,
                float a, float blur, float shade, float drop);
  void panel(D2D1_RECT_F r, UINT32 c = 0x0C0E14, float a = 0.85f);
  void button(int id, D2D1_RECT_F r, const std::wstring& s, bool main, bool enabled = true, float size = 17);
  void link(int id, D2D1_RECT_F r, const std::wstring& s, float size = 15, bool centred = true);
  void icon(const char* d, float x, float y, float size, float width, bool filled_dot = false);
  void tick_mark(float x, float y);
  void field(int id, D2D1_RECT_F r, const std::wstring& hint, bool secret = false, bool mark = false, size_t limit = 200);
  void slider(int id, float x, float y, float w, double pos);
  void faces(const std::vector<std::string>& names, float x, float y, float size, bool centred, bool me);
  void stepper(int id, float y, const char* what, const std::wstring& value, const std::wstring& right, const std::wstring& below, bool first);
  void choice(int id, float y, float h, bool on, const std::wstring& name, const std::wstring& note, const std::wstring& right);
  void result_row(int n, const char* icon, const std::wstring& what, const std::wstring& value, const std::wstring& right, const std::wstring& below, float top);
  float hot(int id) const;
  std::wstring said_quality(const Config& c) const;

  void welcome_page(), ask_page(), run_page(), result_page(), change_page(), quality_page(), old_page(), folders_page(),
      space_page(), start_page(), crew_page(), invite_page(), account_page(), in_page();
  void page_marks();                  // Back, and the dots at the bottom
  void volume_mark();                 // the sound, top right: on the window itself, so it stays there on the way to another page
  int volume_at(D2D1_POINT_2F p, double* pos) const;  // p in the window; S_VOLUME, B_MUTE or 0
  void set_loud(int volume);          // 0..100, and on again when it was muted
  void use_volume();
  ComPtr<ID2D1Bitmap1> shade(Page p, float* strength);

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  fs::path media_;
  Stage stage_;
  Canvas cv_, over_;                  // the page's, the window's
  FilmStrip film_;
  AppSound sound_;
  CrewHub* hub_ = nullptr;
  Config cfg_;

  Page page_ = Page::Welcome;
  bool custom_ = false, finished_ = true, in_game_ = false, active_ = false, frozen_ = false;
  bool film_on_ = false, still_ = false;

  // Coming and going. All times on now()'s clock, -1 = not.
  ComPtr<ID2D1Bitmap1> layer_, old_layer_;
  Page old_page_ = Page::Welcome;
  double page_from_ = 0, page_fade_ = 0.8;       // when this page starts to appear, how long it takes
  double old_from_ = -1, old_fade_ = 0.32;       // when the last one starts to go
  std::string walk_;                             // the walk that brings this page
  double opened_ = 0, leaving_ = -1, dissolve_ = -1;
  bool dirty_ = true, moved_ = true;             // the page needs drawing again; the window does
  Place at_;                                     // this page's
  struct Walk { std::vector<std::array<float, 9>> leaving, coming; int from = 0; };
  std::map<std::string, Walk> walks_;
  std::map<int, ComPtr<ID2D1Bitmap1>> shades_;

  // Mouse and keyboard
  int hover_ = 0, down_ = 0, focus_ = 0, drag_ = 0;
  bool by_keys_ = false, tracking_ = false;
  std::map<int, float> hot_;
  std::vector<int> order_;                       // Tab goes round these
  std::map<int, EditLine> boxes_;
  double caret_from_ = 0, last_ = 0;

  // What the pages show
  BenchView bench_;
  std::vector<std::wstring> run_named_;
  bool tested_ = false;
  std::wstring note_;                            // under the title, when something didn't work
  std::wstring main_dir_, arch_dir_, folder_error_;
  std::vector<DriveInfo> drives_;
  double main_free_ = 0, arch_free_ = 0;
  bool one_drive_ = true, arch_touched_ = false, cap_touched_ = false;
  std::wstring crew_name_;
  Invite invite_;
  JoinInfo info_;
  bool invite_ok_ = false, busy_ = false, joined_ = false;
  double found_from_ = -1;
  std::wstring error_;
  int bad_field_ = 0, taken_ = 0;

  std::thread ticks_;
  std::atomic<bool> tick_on_{false}, tick_waiting_{false};
};

}  // namespace gl::ui
