#pragma once
#include <windows.h>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "clip_render.h"
#include "clip_sound.h"
#include "crew_hub.h"
#include "gl/clip_edit.h"
#include "gl/session.h"
#include "ui/canvas.h"
#include "ui/packs_view.h"
#include "ui/clip_frames.h"
#include "ui/clip_waves.h"
#include "ui/edit_line.h"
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
  bool busy() const;                     // watching something or making a clip: don't take that away
  void say(const std::wstring& t) { toast(t); }
  // Settings live inside this window: `view` is the settings child window, shown
  // below the header when the Settings page is open.
  void set_settings_view(HWND view) { settings_view_ = view; }
  void show_settings_page();
  void set_packs_view(PacksView* v) { packs_view_ = v; }
  void show_packs(const std::string& id = {});  // the game pack store, or one pack's page
  // "There's a game pack for this game", on the Home and Game pages until it's answered. No id: nothing.
  void offer_pack(const std::string& id, const std::wstring& name, const std::wstring& tells) { offer_ = {id, name, tells}; if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  std::function<void(const std::string& id, bool yes)> on_offer;
  void close_settings_page();
  // Picking a theme (look_picker.cpp). first: right after the first setup, or the first time this app has themes.
  struct ThemeCard {
    std::string id;
    std::wstring name, line;
    std::filesystem::path picture;       // empty: the app's own look
    bool here = false, busy = false, needs_app = false;
    int percent = 0;
    std::wstring trouble;
  };
  void set_themes(std::vector<ThemeCard> cards) { themes_ = std::move(cards); if (page_ == Page::Look && hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
  void pick_look(bool first, bool slow, const std::string& now);
  bool picking() const { return page_ == Page::Look; }
  bool at_home() const { return page_ == Page::Home; }
  void show_home() { go(Page::Home); }
  bool on_the_way() const { return on_the_way_; }  // between two pages, in the theme's own way
  std::function<void(const std::string& id)> on_try_theme;   // it's clicked: show it
  std::function<void(const std::string& id)> on_take_theme;  // "Start with Forest", "Done"
  void picture_moved();                  // the theme's picture is another one now
  std::function<void()> on_settings_picture;
  bool always_moves = false;             // for the test pictures: also when the window isn't in use
  void set_in_game(bool on) { if (in_game_ != on) in_game_ = on, picture_rest(); }
  // What's known about the crew, and the page that shows it.
  void set_crew(CrewHub* hub, CrewView* view);
  // Where clips go and what they were last saved as; `on_clip_choices` when that changes.
  struct ClipChoices { std::wstring dir; ClipQuality quality = ClipQuality::High; ClipFormat format = ClipFormat::Mp4; };
  void set_clip_choices(const ClipChoices& c) { choices_ = c; }
  std::function<void(const ClipChoices&)> on_clip_choices;
  // For test pictures: the clip editor, full screen drawn inside the window, the save window at a certain step.
  void show_clip_editor(bool full = false, bool sound = false);
  void show_save_window(int step, bool discord);  // 0 the choices, 1 being saved, 2 done
  void hide_clip_editor();
  // Part of the self-test: makes a clip the way a player does, with clicks and keys (clip_tryout.cpp).
  void try_clipping(const std::string& id, const fs::path& clips, bool h264, const std::function<void(bool, const std::string&, bool)>& check);
  void try_crew_clipping(const std::string& id, const fs::path& clips, bool h264, const std::function<void()>& original_comes,
                         const std::function<void(bool, const std::string&, bool)>& check);
  void point_at_timeline(float part);  // for test pictures: the mouse at 0..1 of the timeline, below 0 away from it
  HWND hwnd() const { return hwnd_; }

  // Stops playback, e.g. when a game starts.
  void stop_playback();
  void show_multicam(bool grid);  // for test pictures: as if every view was here
  void show_crew_clip(bool full, bool grid);  // the same, making a clip with a few cuts in it
  void hide_multicam() { stop_multicam(); demo_here_ = false; demo_shapes_.clear(); angle_id_.clear(); }
  void show_crew_tab() { tab_ = 2; InvalidateRect(hwnd_, nullptr, FALSE); }

 private:
  enum class Page { Home, Game, Match, Crew, Packs, Settings, Look };
  struct Angle {           // a friend's view of the open match
    int video = -1;        // into the crew's videos
    std::wstring name;
    int64_t offset_ms = 0; // their video time + offset = this match's time
    bool cached = false;
  };
  struct Mate {            // someone else of your crew who was in the open match
    std::string owner;
    std::wstring name;
    UINT32 color = 0;
    int copy = -1, full = -1;  // into the crew's videos: the small copy, the original (LAN Mode)
    int64_t offset_ms = 0; // their recording's time + offset = this match's time
    int played = -1;       // into played_: score and moments
    bool lan = false;
  };
  struct Cam {             // multicam: one of the small views
    std::string id;        // upload id, "" = yours
    std::unique_ptr<VideoPlayer> p;
    D2D1_RECT_F at{};      // where it's drawn
    bool jump = true;      // the big one jumped: follow at once
    ULONGLONG jumped = 0;
    ULONGLONG patience = 1500;  // how long it may be behind before it jumps
  };
  struct Source {          // the file someone's view is in at a moment of this match
    std::filesystem::path file;
    int64_t start_ms = 0, length_ms = 0;
  };
  struct Face {            // whose view a clip can cut to; you come first, and everyone keeps their place
    std::string who;       // "" = you
    std::wstring name;
    UINT32 color = 0;
    std::string view;      // the video that shows it, empty for a friend = not here yet
    int mate = -1;
  };
  struct ViewInfo {        // what a video file looks like
    int w = 0, h = 0, fps = 0, kbps = 0;
    std::vector<PictureSpan> spans;
  };
  struct Frame { int w = 1920, h = 1080; CropRect in{0, 0, 1920, 1080}; };  // a video's frame, and the picture inside it
  struct MateKill { int mate = 0; int64_t t = 0; std::wstring label; };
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
  void paint_look();
  void wear_caption();                   // the window's own bar, in the theme's colour
  bool look_click(int id, int arg);
  bool look_key(WPARAM key);
  void take_look();
  void try_look(const std::string& id);
  void picture_rest();                   // moves or stands still, and which place it shows
  // The theme's way from one page to another (gl/themes.h, Move).
  const themes::Move* way_to(Page p) const;
  static int place_of(Page p);           // into themes::kPlaces, -1: none
  void set_out(const themes::Move& m, Page from);  // both pages are there: go
  void arrive();                         // also in the middle of it: the new page, at once
  void draw_child(ID2D1BitmapRenderTarget* on, bool painting);  // painting: in the middle of paint(), so it's being drawn on already
  void sound_rest();                     // may the app be heard now?
  HWND child() const;                    // the page that has a window of its own
  void watch(const CrewVideo& v);
  void share_clip(int clip);
  std::wstring share_state(const nlohmann::json& clip) const;  // "Shared", "Sending…" or nothing
  void paint_header();
  void paint_home();
  void paint_game();
  void paint_match();
  void paint_timeline(Canvas& c, D2D1_RECT_F r, const Entry& e);
  // ---- the clip editor and full screen (match_clip.cpp)
  void start_clip_mode();
  void stop_clip_mode();
  void paint_clip(const Entry& e);                         // the whole page while a clip is being made
  void paint_deck(Canvas& c, D2D1_RECT_F r, const Entry& e);  // timeline, buttons, close-up: below the video, or over it in full screen
  float deck_height() const;
  void paint_mixer(Canvas& c, D2D1_RECT_F r);              // upright faders if there's room, flat rows if not
  void paint_strip(Canvas& c, D2D1_RECT_F r);
  D2D1_RECT_F deck_button(Canvas& c, D2D1_RECT_F r, const std::wstring& t, int id, int arg, const char* icon = nullptr, const wchar_t* key = nullptr, bool accent = false, bool on = true);
  void fit_strip();                                        // the close-up shows the clip with a little room on both sides
  void hear();                                             // the mixer's sound, in step with the picture
  std::vector<ClipTrack> sound_tracks() const;
  std::vector<ClipTrack> tracks_of(const std::string& id) const;  // the same for someone's view
  void press(HWND h, Canvas& c, float x, float y);
  void moved(HWND h, Canvas& c, float x, float y);
  void release(Canvas& c, float x, float y);
  void drag_to(float x, float y);
  void go_to(int64_t t);                                   // jump there; keeps playing, or shows that picture
  bool open_at(int64_t* t, bool quietly = false);          // the right file for that moment; *t becomes its own time
  void send_scrub();                                       // the video goes where the mouse is
  void set_pace();
  void frame_picture();                                    // the video shows the piece that's in the clip; side by side they all fill their place
  std::pair<int, int> picture_size() const;
  static bool is_wide(int w, int h);
  void paint_piece(Canvas& c, D2D1_RECT_F r, int sw, int sh);
  // ---- a clip out of everyone's views (match_clip_crew.cpp)
  bool crew_clip() const { return clip_.on && multicam_; }
  std::vector<Face> faces() const;
  std::string view_for(const std::string& who) const;      // the video that shows them; "" for you, or if it isn't here
  bool films(const std::string& view, int64_t t) const;    // it was recording at that moment
  std::string view_in_clip(int part, int64_t t) const;     // what that part shows there: yours if theirs has nothing
  int part_now() const;                                    // the part that's on: whose view and sound you get
  int held_part() const;                                   // while a slider is held it stays with the part it belongs to
  void cut_to(const std::string& who);
  void follow_cuts();                                      // the playhead got to a cut: over to that view
  bool trade(const std::string& view);                     // the small player that has it open becomes the big one
  void crew_mode(bool on);                                 // multicam switched while a clip is being made
  bool crew_click(int id, int arg);
  const ViewInfo& info_of(const fs::path& file) const;
  Frame frame_of(const std::string& view, int64_t t) const;
  D2D1_RECT_F piece_of(const std::string& view, int64_t t, float pan, bool whole) const;  // 0..1 each way
  float wave_height() const;                               // the sound under the cuts, if there's room
  void paint_waves(Canvas& c, D2D1_RECT_F r);
  float part_height() const;                               // the row with the sound of one part
  void paint_views(Canvas& c, D2D1_RECT_F r, bool grid, bool over);  // over: on top of a full screen video
  void paint_blocks(Canvas& c, D2D1_RECT_F r);             // the strip: who's in the clip when
  void paint_part(Canvas& c, D2D1_RECT_F r);               // the sound of the part you're in, and how its picture fits
  void paint_chips(Canvas& c, D2D1_RECT_F r);              // the part you clicked: somebody else, or gone
  void paint_slider(Canvas& c, D2D1_RECT_F r, const ClipTrack& t, const ClipMix& m, const std::wstring& name);  // name above it, one row
  D2D1_RECT_F side_panel() const;                          // in full screen: where everyone's view is
  void paint_side();
  void wait_for(Canvas& c, D2D1_RECT_F pic, int video);    // a video that's still on its way
  void paint_full(const Entry& e);
  void clip_tick();
  bool clip_click(int id, int arg);
  bool clip_key(WPARAM k);
  void go_full(bool on);
  void paint_bar();                                        // full screen: what lies over the video
  void bar_tick();
  void wake();                                             // somebody touched something
  static LRESULT CALLBACK bar_proc(HWND, UINT, WPARAM, LPARAM);
  // ---- the save window (clip_save.cpp)
  void open_save();
  void close_save();
  void paint_save();
  bool save_click(int id, int arg);
  void save_clip();
  bool save_key(WPARAM k);
  struct ClipDone { bool ok = false, stopped = false; int64_t bytes = 0; std::wstring why; std::string waited; std::wstring file; };  // waited: which of the waiting clips
  void saved_clip(const ClipDone& d);
  struct SmallPart {
    size_t piece = 0;                                      // into ClipSource::pieces
    int part = 0;                                          // of the clip
    std::string owner, session;
    std::wstring name;
    int64_t from_ms = 0, to_ms = 0;                        // on their recording's clock
    int64_t bytes = 0;                                     // what it takes to get the original
    bool there = false;                                    // it's on the server, so nobody has to be asked
  };
  struct ClipSource {
    std::vector<RenderPiece> pieces;
    int w = 0, h = 0, fps = 0, kbps = 0;
    bool cropped = false, one = false;                     // one: nothing changes in the picture, so it can be copied
    std::vector<SmallPart> small;                          // the pieces made of a friend's small copy
  };
  ClipSource clip_source() const;
  ClipOutput save_plan() const;
  fs::path clips_folder() const;
  // ---- clips that wait for friends' originals (clip_wait.cpp)
  enum class Wait { Asked, Coming, Here, No };             // for a yes; for the file; got it; won't come
  static const nlohmann::json& waiting_in(const Session& s);
  int original_of(const std::string& owner, const std::string& session, int64_t from, int64_t to) const;  // into the crew's videos, or -1
  std::vector<SmallPart> small_parts() const;
  std::wstring small_names() const;
  void save_later(const fs::path& dst, const std::string& label, const std::string& heard);
  Wait wait_of(const nlohmann::json& wants, int64_t asked_ms, int* video) const;
  std::wstring wait_text(const nlohmann::json& waiting) const;
  void make_waiting(const std::string& now_id = {});       // now_id: that one at once, with the small copies
  void waited_clip(const ClipDone& d);
  void drop_waiting(int i);
  // ---- the crew next to the video, and everyone's view at once (match_crew.cpp)
  void paint_crew(D2D1_RECT_F r, const Entry& e, bool beside);  // beside the video, or as a tab in a small window
  void paint_multicam(D2D1_RECT_F r, bool grid);
  void paint_tile(Canvas& c, D2D1_RECT_F pic, const std::string& id);
  void pill(D2D1_RECT_F r, const std::wstring& t, int id, int arg = 0, bool accent = false);
  std::vector<Mate> mates() const;
  std::vector<MateKill> mate_kills(const std::vector<Mate>& ms) const;  // in this match's time, in order
  int64_t offset_of(const std::string& owner, const std::string& session_id, const std::string& match_key, const std::string& start_utc) const;
  bool here(int video) const;                              // downloaded, every part of it
  std::vector<int> parts_of(int video) const;              // an original comes in more parts if the game changed resolution
  int64_t bytes_of(int video) const;
  double progress_of(int video) const;                     // 0..1 on its way, -1 not, -2 it failed
  std::string view_of(const Mate& m, bool big = true) const;  // the best view of theirs that's here ("" = none); a small one takes the small copy
  std::vector<std::string> all_views() const;              // you ("") and every friend whose view is here, to be shown small
  std::string owner_of(const std::string& id) const;       // "" = you
  Source source_of(const std::string& id, int64_t t) const;
  void ask_who_played(bool now);
  void watch_mate(int mate, int64_t at);
  void full_quality_menu(int mate);
  void start_multicam();
  void stop_multicam();
  void show_big(const std::string& id);                    // swap it with the one that's big now
  void follow();                                           // every small view keeps up with the big one
  void place_cams();
  void download_video(int video, bool then_play, int64_t at = -1);
  void ask_for(const CrewVideo& v, int64_t from, int64_t to);
  std::vector<Angle> angles() const;
  int64_t pos_ms() const;  // the playhead in this match's time, whichever view is playing
  std::wstring game_title(const std::string& game_id) const;
  void choose_audio(D2D1_RECT_F at);
  void measure_tracks();
  void click(Canvas& c, float x, float y);
  void go(Page p);
  void scroll(float dy);
  const Group* group() const;
  const Entry* match() const;
  int match_index() const;
  void play_from(int64_t ms);
  void place_player();
  void delete_match();
  void export_clip(int64_t start_ms, int64_t end_ms, const std::string& label, int highlight);
  int64_t time_at(float x) const;
  void toast(const std::wstring& t);
  float dip(int px) const;

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  RECT born_{};  // where it was made: still there when it is first shown? Then it goes to the middle of the screen
  HWND settings_view_ = nullptr;
  std::vector<ThemeCard> themes_;
  struct { bool first = false, slow = false; std::string id; Page back = Page::Home; } look_;
  bool active_ = false, in_game_ = false;
  bool on_the_way_ = false;
  ULONGLONG left_at_ = 0;
  Canvas child_copy_;
  D2D1_RECT_F banner_{};                 // the top of a game's page
  PacksView* packs_view_ = nullptr;
  struct { std::string id; std::wstring name, tells; } offer_;
  void paint_offer();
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
  float crew_scroll_ = 0, crew_content_h_ = 0;
  D2D1_RECT_F crew_box_{};
  D2D1_RECT_F markers_box_{}, timeline_{}, video_{};
  int64_t timeline_ms_ = 0;
  float mouse_x_ = -1, mouse_y_ = -1;
  int hover_id_ = 0, hover_arg_ = 0;
  bool tracking_ = false;
  // Clip editor and full screen
  struct Clipper {
    bool on = false;
    std::string match;            // the one it was made for: come back and it's still there
    ClipEdit edit;
    int64_t from = 0, to = 1000;  // what the close-up shows
    bool preview = false;
    bool demo = false;            // for test pictures: there's no real video
    // The tracks of the video you see. In a crew clip also of the next ones, silent, so a cut has no gap.
    std::map<std::filesystem::path, std::unique_ptr<SoundPlayer>> sounds;
    SoundPlayer* sound = nullptr;
    // Crew clip
    int shown = 0;                // the part whose view is on
    int sel = -1;                 // the part that was clicked on the strip
    int pressed = -1;             // the part under the mouse when it went down
    int cut = 0;                  // the cut being dragged
    int held_part = 0;            // the part whose slider or picture is being dragged
    bool mixer_open = false;      // in full screen
    D2D1_RECT_F strip{};
    std::array<D2D1_RECT_F, kClipSounds> fader{};
    D2D1_RECT_F piece{};          // the little picture of a super wide screen
    bool upright = true;
    int held = 0;                 // the slider being dragged, a ClipSound
  };
  Clipper clip_;
  ClipFrames frames_;
  SoundWaves waves_;
  ClipChoices choices_;
  struct Saving {
    bool open = false;
    int step = 0;                 // 0 choosing, 1 being made, 2 done, 3 waiting for friends
    bool full = true;             // get friends' views in full quality first
    std::string waiting;          // which waiting clip step 3 is about
    ClipSaving how;
    EditLine name;
    bool typing = false;
    std::filesystem::path file;   // what it became
    int64_t bytes = 0;
    ClipSource from;              // what it's made of, looked up when the window opens
    std::shared_ptr<std::atomic<double>> progress;
    std::shared_ptr<std::atomic<bool>> cancel;
  };
  Saving save_;
  int drag_ = 0;                  // a Dragged
  float press_x_ = 0;
  bool dragged_ = false;          // the mouse really moved since it was pressed
  int64_t scrub_ = -1, scrub_sent_ = -1;  // where the timeline is being dragged to
  ULONGLONG scrub_at_ = 0;
  bool was_on_ = false;           // it played before it was dragged
  bool full_ = false, full_demo_ = false;
  bool trying_ = false;         // the self-test is at work: nothing may wait for a click
  WINDOWPLACEMENT before_full_{sizeof(WINDOWPLACEMENT)};
  LONG_PTR style_before_ = 0;
  HWND bar_ = nullptr, side_ = nullptr;  // over a full screen video: the buttons, and everyone's view
  Canvas bar_cv_, side_cv_;
  float bar_a_ = 0;               // 0 gone, 1 there
  ULONGLONG woke_ = 0;
  POINT cursor_{};
  int tab_ = 0;                // right column: 0 markers, 1 highlights & clips, 2 the crew (small window)
  std::atomic<int> exporting_{0};
  bool making_waiting_ = false, looked_for_waiting_ = false;
  std::set<std::string> waited_badly_;  // waiting clips that failed: not again by themselves
  // Audio: which track plays, and what a saved clip gets.
  int audio_ = 0;
  bool mic_mono_ = false;
  std::string measured_;       // the recording whose tracks were looked at last
  D2D1_RECT_F audio_btn_{};
  // Crew
  CrewHub* hub_ = nullptr;
  CrewView* crew_view_ = nullptr;
  const CrewData& crew() const;
  std::string angle_id_;   // upload id of the friend's view playing, empty = yours
  std::vector<CrewPlayed> played_;  // the crew's matches around the open one
  std::string played_for_;          // which match that was asked for
  ULONGLONG played_at_ = 0;
  bool multicam_ = false, grid_ = false, demo_here_ = false;
  std::vector<Cam> cams_;
  mutable std::map<std::filesystem::path, ViewInfo> infos_;
  std::map<std::string, std::pair<int, int>> demo_shapes_;  // for test pictures: someone with a super wide screen
  mutable std::map<std::string, ULONGLONG> seen_here_;  // when a friend's video was last seen on this PC
  std::vector<MateKill> kills_;     // what's drawn now, for the clicks
  int hover_kill_ = -1;             // the friend's kill on the timeline under the mouse
  std::vector<std::string> shown_;  // multicam: whose tile is where, for the clicks
  std::wstring toast_;
  DWORD toast_until_ = 0;
};

}  // namespace gl::ui
