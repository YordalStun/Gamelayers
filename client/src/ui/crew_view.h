#pragma once
#include <windows.h>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "crew_hub.h"
#include "server_link.h"
#include "ui/canvas.h"

namespace gl::ui {

// Everything about the crew, inside the Library window below its header:
//   not connected   the Connect screens (self-hosted now, cloud later), joining, signing in
//   Crew            who's online and what friends shared
//   Clips           asking friends for clips and answering them
//   Transfers       videos going up and coming down
//   You             the name the crew sees, password, your PCs
//   Admin           the server's own pages, for its owner only
//
// Drawn like the rest of the app. Screens are drawn from the data at hand every
// time; what a click does is said right where the button is drawn.
class CrewView {
 public:
  enum class Page { Crew, Clips, Transfers, You, Overview, People, Lan, Storage, Encoding, Address, Log };

  std::function<void(const CrewVideo&)> on_watch;             // play it (in sync, if you were there too)
  std::function<bool(const CrewVideo&)> was_there;            // you have your own recording of that match
  std::function<void()> on_account;                           // joined, signed in or out: the app catches up
  std::function<void()> on_setup_file;                        // "I have a setup file"
  std::function<void(bool)> on_share_games;
  std::function<MatchFolders()> recordings;

  void create(HINSTANCE inst, HWND parent, CrewHub* hub);
  HWND hwnd() const { return hwnd_; }
  void picture_moved() { cv_.picture_soon(); }  // the theme's picture behind it is another one
  void visible(bool on);                                      // shown or hidden: starts and stops asking the server
  void open(Page p);
  Page page() const { return page_; }
  void set_server(const std::wstring& text, bool mismatch) { server_text_ = text; mismatch_ = mismatch; redraw(); }
  // LAN Mode: `here` = the server is on this network, `on` = it's switched on, wherever this PC is.
  struct Lan { bool here = false, on = false; int waiting = 0; int64_t waiting_bytes = 0; bool operator==(const Lan&) const = default; };
  void set_lan(const Lan& l) { if (l != lan_) { lan_ = l; redraw(); } }
  void set_share_games(bool on) { share_games_ = on; redraw(); }
  void toast(const std::wstring& t);
  void redraw() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  // Screenshots: a screen that otherwise takes clicking to get to.
  void demo_connect(const JoinInfo* info);                    // null = the first Connect screen
  void demo_ask(const std::string& username) { ask_about(username); }
  void demo_tick(std::set<std::string> ids) { ticked_ = std::move(ids); redraw(); }
  void demo_scroll(float y) { scroll_ = y; redraw(); }

 private:
  using Click = std::function<void()>;
  using json = nlohmann::json;
  enum class Look { Plain, Main, Danger, Quiet };
  struct Opt { json value; std::wstring label; };
  struct Box { HWND h = nullptr; bool seen = false; D2D1_RECT_F at{}; std::wstring hint; };

  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  static LRESULT CALLBACK box_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void paint();
  void paint_nav();
  void paint_overlay();
  float dip(int px) const;
  void go(Page p);
  void data_changed();
  void tick();

  // ---- drawing helpers (crew_view.cpp)
  bool hover(D2D1_RECT_F r) const { return !overlay_now_ && inside(r, mouse_x_, mouse_y_); }
  void act(D2D1_RECT_F r, Click f);                           // this area can be clicked
  float button(float x, float y, const std::wstring& t, Look look, Click f, bool from_right = false);  // returns its width
  float button_width(const std::wstring& t);
  float link(float x, float y, const std::wstring& t, Click f, float size = 13);
  D2D1_RECT_F card(float x, float y, float w, float h, UINT32 edge = 0);
  float title(const std::wstring& t, const std::wstring& sub);  // the page's heading; moves y_
  void section(const std::wstring& t, float gap = 26);
  void meter(D2D1_RECT_F r, double frac, bool warn = false);
  void avatar(float cx, float cy, float radius, const std::wstring& name, const std::string& state = {});
  void empty_note(const std::wstring& t);
  float note(const std::wstring& t, UINT32 color = kMuted, float size = 13.5f);  // a paragraph across the page
  // One line of settings: what it is on the left, the control on the right.
  void row_label(const std::wstring& l, const std::wstring& hint, float h, float control_w);
  void row_end(float h);
  void row_toggle(const std::wstring& l, const std::wstring& hint, bool on, std::function<void(bool)> f);
  void row_choice(const std::wstring& l, const std::wstring& hint, const std::vector<Opt>& opts, const json& now, std::function<void(const json&)> f, float w = 230);
  void row_stepper(const std::wstring& l, const std::wstring& hint, const std::wstring& shown, std::function<void(int)> f);
  void choice_box(D2D1_RECT_F r, const std::vector<Opt>& opts, const json& now, std::function<void(const json&)> f, const std::wstring& none = {});
  // A real Windows text box in a drawn frame. It keeps what's typed for as long as it's drawn.
  void box(const std::string& id, D2D1_RECT_F r, const std::wstring& hint, bool password = false, const std::wstring& initial = {}, int limit = 200);
  float labelled_box(const std::string& id, float x, float y, float w, const std::wstring& label, const std::wstring& hint, bool password = false,
                     const std::wstring& initial = {}, int limit = 200);
  std::wstring typed(const std::string& id) const;
  void focus(const std::string& id);
  void place_boxes();
  void drop_boxes();
  void next_box(HWND from, bool back);
  void copy(const std::wstring& t, const std::wstring& said);
  bool sure(const std::wstring& question, bool danger = true);
  void show_secret(const std::wstring& title, const std::wstring& text, const std::wstring& secret);

  // ---- connecting (crew_join.cpp)
  void paint_connect();
  void paint_join();
  void paint_sign_in();
  void paint_new_password();
  void check_invite();
  void send_join();
  void connected(const std::wstring& said);
  void fail(const std::wstring& why, const std::string& at = {}) { form_error_ = why; form_bad_ = at; busy_ = false; redraw(); if (!at.empty()) focus(at); }
  float form_note(float x, float y, float w);                 // the error under a form, if any; returns its height

  // ---- the crew (crew_pages.cpp)
  void paint_crew();
  void lan_card();
  void paint_clips();
  void paint_pick();                                          // choosing one of your clips to send
  void paint_ask();
  void paint_transfers();
  void paint_you();
  void video_row(const CrewVideo& v);
  void request_row(const CrewRequest& r);
  bool video_button(const CrewVideo& v, float right, float y);  // Download / 40% / Watch
  void ask_about(const std::string& username);
  void answer(const CrewRequest& r, bool yes);
  void send_clip(const LocalClip& c, int64_t request_id);
  std::wstring friend_state(const CrewMember& m) const;

  // ---- admin (crew_admin.cpp)
  void paint_overview();
  void paint_server_update(const json& overview);
  void paint_people();
  void paint_lan();
  void paint_storage();
  void paint_encoding();
  void paint_address();
  void paint_log();
  const json* admin(const std::string& path);                 // what the server last said, null until it has
  void load(const std::string& path);
  void load_page();
  void tell(const std::string& path, json body, const std::wstring& said, std::function<void(const json&)> then = {});
  void set(const std::string& key, json value);               // a server setting: shown at once, sent a moment later
  void send_settings();

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  CrewHub* hub_ = nullptr;
  Canvas cv_;
  Page page_ = Page::Crew;
  bool visible_ = false;
  float x_ = 0, y_ = 0, w_ = 0;       // where the page is being drawn: left edge, next free line, width
  float scroll_ = 0, content_h_ = 0;
  float mouse_x_ = -1, mouse_y_ = -1;
  int hover_arg_ = -1;
  bool tracking_ = false;
  std::vector<Click> clicks_;
  Click enter_;                       // what Enter does in a form
  std::map<std::string, Box> boxes_;
  HFONT font_ = nullptr;
  UINT font_dpi_ = 0;
  HBRUSH box_brush_ = nullptr;
  std::wstring server_text_;
  bool mismatch_ = false, share_games_ = true;
  Lan lan_;
  std::wstring toast_;
  uint64_t seen_transfers_ = 0;

  // A card on top of the page with something to copy or remember.
  struct Secret { std::wstring title, text, secret; };
  std::unique_ptr<Secret> overlay_;
  bool overlay_now_ = false;          // drawing under it: nothing reacts

  // Connecting
  enum class Join { Choose, Form } join_ = Join::Choose;
  Invite invite_;
  JoinInfo info_;
  bool busy_ = false, replacing_ = false;
  std::wstring form_error_;
  std::string form_bad_;
  // Clips
  bool asking_ = false, picking_ = false;
  std::string ask_who_;
  int64_t pick_for_ = 0;              // the request being answered, 0 = sharing
  std::vector<LocalClip> clips_;
  // Admin
  std::map<std::string, json> admin_;
  std::map<std::string, bool> loading_;
  std::string admin_error_;
  json unsent_ = json::object();      // settings changed but not sent yet
  int64_t last_load_ = 0;
  std::string editing_;               // whose name the owner is changing
  std::set<std::string> ticked_;      // videos on the server, picked to delete together
};

// Words for times, shared by the pages.
std::wstring ago(const std::string& utc);         // "just now", "5 min ago", "yesterday"
std::wstring lasting(const std::string& utc);     // "for 12 min"
std::wstring local_day(const std::string& utc, bool with_time = true);  // "Today, 21:14"
std::wstring size_words(int64_t bytes);           // "3.1 GB"
std::wstring speed_words(double bytes_per_s);     // "4.2 MB/s"

}  // namespace gl::ui
