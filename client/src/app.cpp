// Lobby Tapes client: tray app that records games automatically.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <atomic>
#include <cstdio>
#include <exception>
#include <typeinfo>
#include <format>
#include <memory>
#include <thread>
#include "after_match.h"
#include "gl/background.h"
#include "gl/config.h"
#include "gl/lan.h"
#include "gl/log.h"
#include "ffmpeg.h"
#include "gl/version.h"
#include "hotkeys.h"
#include <algorithm>
#include "game_adapter.h"
#include "pack_store.h"
#include "online.h"
#include "paths.h"
#include "recorder.h"
#include "benchmark.h"
#include "selftest.h"
#include "crew_hub.h"
#include "server_link.h"
#include "sync.h"
#include "updater.h"
#include "ui/crew_view.h"
#include "ui/gfx.h"
#include "ui/library.h"
#include "ui/settings.h"
#include "ui/splash.h"
#include "ui/splash_film.h"
#include "screenshots.h"
#include "game_detect.h"
#include "archive.h"
#include "gl/games.h"
#include "ui/overlay.h"
#include "ui/packs_view.h"
#include "ui/ambience.h"
#include "ui/backdrop.h"
#include "ui/look.h"
#include "theme_store.h"
#include "ui/setup.h"
#include "guard.h"

namespace gl {
namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_MARKER = WM_APP + 2;     // lParam: Marker* (owned by receiver)
constexpr UINT WM_FINISHED = WM_APP + 3;   // lParam: Session* (owned by receiver)
constexpr UINT WM_SHOW_LIBRARY = WM_APP + 4;  // wParam: 1 = only look whether an update didn't get in
constexpr UINT WM_BENCH = WM_APP + 6;      // lParam: ui::BenchView* (owned by receiver)
constexpr UINT WM_THEMES = WM_APP + 42;    // the themes have news
constexpr UINT WM_AFTER = WM_APP + 44;     // lParam: std::wstring* (owned by receiver): moments that came after the match
constexpr UINT WM_LOOK = WM_APP + 43;      // the picture behind the pages is another one
constexpr UINT WM_PACKS = WM_APP + 41;     // the game pack store has news
constexpr UINT WM_SERVER = WM_APP + 5;     // lParam: ServerState* (owned by receiver)
enum { HK_MARKER = 1, HK_TOGGLE, HK_LIBRARY };
// MENU_QUIT keeps its number for good: a new version closes an older one that's still running by sending it.
enum { MENU_LIBRARY = 100, MENU_MARK, MENU_PAUSE, MENU_RECORDINGS, MENU_ABOUT, MENU_QUIT = 107, MENU_SETTINGS, MENU_NEVER, MENU_CREW, MENU_UPDATE };
constexpr UINT_PTR TIMER_DETECT = 1, TIMER_STATUS = 2, TIMER_SERVER = 3, TIMER_AFTER_SPLASH = 4;

struct Found {
  const GameEntry* game = nullptr;
  DWORD pid = 0;
  HWND hwnd = nullptr;
};

struct WindowSearch {
  DWORD pid;
  HWND best = nullptr;
  long area = 0;
};

HWND main_window_of(DWORD pid) {
  WindowSearch ws{pid};
  EnumWindows(
      [](HWND h, LPARAM lp) -> BOOL {
        auto* s = reinterpret_cast<WindowSearch*>(lp);
        DWORD p = 0;
        GetWindowThreadProcessId(h, &p);
        if (p != s->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
        if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
        RECT r;
        GetClientRect(h, &r);
        long area = (long)(r.right - r.left) * (r.bottom - r.top);
        if (area > s->area) { s->area = area; s->best = h; }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&ws));
  return ws.best;
}

bool find_pid_alive(DWORD pid) {
  HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
  if (!p) return false;
  const bool alive = WaitForSingleObject(p, 0) == WAIT_TIMEOUT;
  CloseHandle(p);
  return alive;
}

DWORD find_pid(const std::string& exe) {
  const std::wstring w = widen(exe);
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;
  PROCESSENTRY32W pe{sizeof(pe)};
  DWORD pid = 0;
  for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
    if (_wcsicmp(pe.szExeFile, w.c_str()) == 0) { pid = pe.th32ProcessID; break; }
  CloseHandle(snap);
  return pid;
}

class App {
 public:
  // after_setup: the setup just installed this version and shows the splash itself.
  int run(HINSTANCE inst, bool start_in_tray, bool after_setup);

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void tray_add();
  void tray_update();
  void tray_menu();
  void notify(const std::wstring& title, const std::wstring& text);
  void detect();
  bool quiet_game();
  void start_recording(const Found& f);
  void stop_recording(const char* why);
  void add_manual_marker();
  void on_marker(Marker* m);
  void update_status();
  void about();
  void import_setup();
  void check_server();
  void account_changed();
  void update_presence();
  void apply_settings(const Config& c);
  void open_settings(int page = 0);
  void open_setup();          // the first setup, also again from Settings
  void open_library();        // or the first setup while that is open
  void never_record_current();
  void selftest_from_ui();
  void start_benchmark(const Config* with = nullptr);
  bool can_restart() const;  // nothing is being recorded, saved or tested
  bool nobody_uses_it();
  void install_update(bool in_tray);
  void update_updates();
  void follow_lan();
  void show_offer();          // a pack for a game that was recorded for the first time
  void themes_changed();      // cards for the picker, and the worn one when more of it is here
  void wear_theme(const std::string& id, bool with_light);
  void pick_theme(bool first);
  void ask_for_theme(bool after_setup = false);  // once, the first time the main window is open and there's something to choose; and after every first setup

  HINSTANCE inst_ = nullptr;
  HWND hwnd_ = nullptr;
  Config cfg_;
  std::wstring build_text_;
  NOTIFYICONDATAW nid_{};
  ui::TrayState tray_state_ = ui::TrayState::Idle;
  HICON tray_icon_ = nullptr;
  ui::Badge badge_;
  CrewHub hub_;
  ui::CrewView crew_;
  ui::LibraryWindow library_;
  ui::SettingsWindow settings_;
  ui::SetupWindow setup_;
  std::unique_ptr<PackStore> packs_;
  AfterMatch after_;          // moments that a website knows after the match
  bool has_deadlock_ = false;  // its pack is here
  std::unique_ptr<ThemeStore> themes_;
  int worn_files_ = 0;
  ui::PacksView packs_view_;

  std::unique_ptr<Recorder> rec_;
  std::unique_ptr<GameAdapter> adapter_;  // the game pack's events, while it records
  // Games that stay open between matches (CS2): listens while the game is open
  // and not recording, so recording starts when a match does.
  std::unique_ptr<GameAdapter> watch_;
  DWORD watch_pid_ = 0;
  std::wstring watch_name_;  // a copy: settings can replace cfg_.games
  int64_t watch_since_ = 0;
  Found current_;
  HANDLE game_proc_ = nullptr;
  std::atomic<int> finishing_{0};
  std::atomic<int> picturing_{0};  // recordings that can be watched, while their pictures are made
  std::string note_match_;         // the match the last notification is about: a click opens it
  std::string just_played_;        // the last match, until it has been looked at
  int64_t just_played_at_ = 0;
  std::atomic<bool> benching_{false}, bench_cancel_{false};  // the PC test from Settings
  bool paused_ = false;
  DWORD ignore_pid_ = 0;  // a game the user stopped by hand: don't restart until it exits
  GameEntry other_;       // the game without a game pack being recorded (Found points here)
  DWORD other_pid_ = 0;   // candidate seen on the last checks, and for how many
  int other_seen_ = 0;
  std::optional<packs::Pack2> pack_;   // the downloaded pack of the game being recorded
  struct { std::string exe, title, name; } played_;  // the last game without a pack
  ServerState server_;
  std::atomic<bool> server_checking_{false};
  SyncWorker sync_;
  ArchiveWorker archive_;
  bool told_signin_ = false;
  Updater updater_;
  InstallAttempt attempt_;    // the last update that was started, if it didn't get in
  std::string updated_;       // set when this is the first start of a new version: its news
  uint64_t unused_since_ = 0;
  int64_t lan_said_ = 0;      // the LAN party that was mentioned while a video or a clip was open
};

void App::show_offer() {
  if (played_.exe.empty() || (rec_ && rec_->recording())) return;
  if (const auto o = packs_->offer(played_.exe, played_.title, played_.name)) library_.offer_pack(o->id, widen(o->name), widen(o->tells));
}

// Something fills the screen: a game, a film, a presentation.
bool screen_taken() {
  QUERY_USER_NOTIFICATION_STATE q = QUNS_ACCEPTS_NOTIFICATIONS;
  if (FAILED(SHQueryUserNotificationState(&q))) return false;
  return q == QUNS_BUSY || q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE;
}

bool game_running(const Config& c) {
  for (auto& g : c.games) if (!g.process.empty() && find_pid(g.process)) return true;
  return find_pid("LeagueClientUx.exe") != 0 || screen_taken();
}

// A version that was downloaded last time goes in before the app opens: its setup shows the splash,
// installs it and opens it. Not when a game is running, and not again and again if it doesn't work.
bool install_waiting_update(bool in_tray) {
  const Config cfg = load_config(paths::config_file());
  if (!cfg.auto_update) return false;
  const auto u = update::waiting(update::my_build());
  if (!u || !may_install_by_itself(update::last_attempt(), u->build) || game_running(cfg)) return false;
  return update::start_install(*u, in_tray, true);
}

int App::run(HINSTANCE inst, bool start_in_tray, bool after_setup) {
  inst_ = inst;
  const fs::path cfg_path = paths::config_file();
  cfg_ = load_config(cfg_path);
  if (!fs::exists(cfg_path)) save_config(cfg_path, cfg_);
  build_text_ = widen(version_name()) + L" \u00b7 " + widen(build_label());

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesMain";
  RegisterClassW(&wc);
  // Hidden top-level window (not message-only: it must receive TaskbarCreated).
  hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, L"LobbyTapesMain", L"Lobby Tapes", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, this);

  attempt_ = update::last_attempt();
  if (attempt_.build && this_build().build >= attempt_.build) {
    updated_ = attempt_.notes.empty() ? "You have the newest version." : attempt_.notes.substr(0, attempt_.notes.find('\n'));
    log_info("updated to build {}", this_build().build);
    update::forget_attempt();
    attempt_ = {};
  } else if (attempt_.build) log_warn("build {} didn't get in (tried {} times)", attempt_.build, attempt_.tries);

  // The very first start opens with the first setup, whose film is a splash of its own.
  const bool first = !cfg_.welcome_done && !start_in_tray;
  if (!after_setup && !first) ui::show_splash(inst, build_text_, ui::splash_film(paths::exe_dir() / L"splash.mp4"));
  // Started by hand: open the Library once the splash is done. Started with
  // Windows (--tray): stay quietly in the tray.
  if (!start_in_tray) SetTimer(hwnd_, TIMER_AFTER_SPLASH, after_setup || first ? 30 : 1900, nullptr);
  badge_.init(inst);
  library_.create(inst, paths::recordings(cfg_).wstring(), widen(version_shown()));
  library_.set_archive_dir(paths::archive(cfg_).wstring());
  library_.set_storage_cap(storage_limit_gb(cfg_));
  library_.set_mic_mono(cfg_.mic_mono);
  library_.on_settings = [this] { open_settings(); };
  library_.set_clip_choices({widen(cfg_.clips_dir), clip_quality_from(cfg_.clip_quality), clip_format_from(cfg_.clip_format)});
  library_.on_clip_choices = [this](const ui::LibraryWindow::ClipChoices& c) {
    cfg_.clips_dir = narrow(c.dir);
    cfg_.clip_quality = to_string(c.quality);
    cfg_.clip_format = to_string(c.format);
    save_config(paths::config_file(), cfg_);
    settings_.set_cfg(cfg_);  // it saves its own copy: this has to be in it
  };
  library_.on_update = [this] { install_update(false); };
  themes_ = std::make_unique<ThemeStore>(paths::app_data() / L"themes");
  ui::backdrop().set_calm(!cfg_.animations);
  ui::backdrop().start(hwnd_, WM_LOOK);
  ui::ambience().start(update::media_folder());
  ui::ambience().set(cfg_.sounds, cfg_.sound_volume);
  library_.on_try_theme = [this](const std::string& id) { wear_theme(id, true); };
  library_.on_take_theme = [this](const std::string& id) {
    cfg_.theme = id;
    cfg_.theme_picked = true;
    save_config(paths::config_file(), cfg_);
    settings_.set_cfg(cfg_);
    log_info("theme: {}", id);
    if (ui::worn().id != id) wear_theme(id, false);
    themes_changed();
  };
  library_.on_settings_picture = [this] { settings_.picture_moved(); };
  settings_.on_theme = [this] { pick_theme(false); };
  if (cfg_.theme_picked) wear_theme(cfg_.theme, false);
  themes_changed();
  themes_->start(hwnd_, WM_THEMES);
  themes_->look();
  if (cfg_.theme_picked && cfg_.theme != "low") themes_->get(cfg_.theme);
  packs_ = std::make_unique<PackStore>(paths::app_data() / L"packs");
  packs_view_.create(inst, library_.hwnd(), packs_.get());
  library_.set_packs_view(&packs_view_);
  library_.on_offer = [this](const std::string& id, bool yes) {
    packs_->offered(id);
    if (!yes) return;
    packs_->get(id);
    library_.show_packs(id);
  };
  packs_->start(hwnd_, WM_PACKS);
  packs_->look();
  ui::adopt_old_start_entry();
  settings_.create(inst, widen(version_shown()), library_.hwnd());  // a page of the Library, not its own window
  library_.set_settings_view(settings_.hwnd());
  settings_.on_close = [this] { library_.close_settings_page(); };
  settings_.on_changed = [this](const Config& c) { apply_settings(c); };
  settings_.on_open_crew = [this] { library_.show_crew(server_.configured ? ui::CrewView::Page::You : ui::CrewView::Page::Crew); };
  hub_.start(inst);
  hub_.on_notify = [this](const std::wstring& title, const std::wstring& text) { notify(title, text); };
  hub_.on_wake_sync = [this] { sync_.wake(); };
  crew_.create(inst, library_.hwnd(), &hub_);
  crew_.recordings = [this] { return paths::matches(cfg_); };
  crew_.on_setup_file = [this] { import_setup(); };
  crew_.on_account = [this] { account_changed(); };
  crew_.on_share_games = [this](bool on) {
    cfg_.share_games = on;
    save_config(paths::config_file(), cfg_);
    settings_.set_cfg(cfg_);
    sync_.set_share_games(on);
  };
  crew_.set_share_games(cfg_.share_games);
  library_.set_crew(&hub_, &crew_);
  settings_.on_selftest = [this] { selftest_from_ui(); };
  settings_.on_update = [this] {
    if (updater_.ready()) install_update(false);
    else updater_.look_now();
  };
  settings_.on_bench_start = [this] { start_benchmark(); };
  settings_.on_bench_stop = [this] { bench_cancel_ = true; };
  if (auto last = load_benchmark()) settings_.set_bench({ui::BenchView::Idle, 0, L"", *last});
  settings_.on_first_setup = [this] { open_setup(); };
  setup_.create(inst, L"Lobby Tapes", update::media_folder());
  setup_.set_hub(&hub_);
  setup_.on_test_start = [this](const Config& c) { start_benchmark(&c); };
  setup_.on_test_stop = [this] { bench_cancel_ = true; };
  setup_.on_joined = [this] {
    account_changed();
    hub_.refresh();
  };
  setup_.on_finish = [this](const Config& c) {
    save_config(paths::config_file(), c);
    apply_settings(c);
    settings_.set_cfg(cfg_);
    crew_.set_share_games(cfg_.share_games);
    sync_.set_share_games(cfg_.share_games);
    sync_.wake();
    // Right behind the setup, in the same place: it comes out of the forest's light.
    WINDOWPLACEMENT at{sizeof(at)};
    if (GetWindowPlacement(setup_.hwnd(), &at)) {
      if (at.showCmd == SW_SHOWMINIMIZED) at.showCmd = SW_SHOWNORMAL;
      SetWindowPlacement(library_.hwnd(), &at);
    }
    library_.show();
    ask_for_theme(true);
  };
  tray_add();
  log_info("tray icon added, Library ready");

  register_hotkey(hwnd_, HK_MARKER, cfg_.hotkey_marker);
  register_hotkey(hwnd_, HK_TOGGLE, cfg_.hotkey_toggle);
  register_hotkey(hwnd_, HK_LIBRARY, cfg_.hotkey_library);
  SetTimer(hwnd_, TIMER_DETECT, 1000, nullptr);
  SetTimer(hwnd_, TIMER_STATUS, 1000, nullptr);
  SetTimer(hwnd_, TIMER_SERVER, 5 * 60 * 1000, nullptr);

  // Finish anything a crash or power cut left behind, off the UI thread.
  ++finishing_;
  background([this, dir = paths::recordings(cfg_)] {
    guarded("recovering sessions", [&] { recover_sessions(dir); });
    --finishing_;
    PostMessageW(hwnd_, WM_FINISHED, 0, 0);
  });
  server_ = load_server_state();
  check_server();
  sync_.set_share_games(cfg_.share_games);
  sync_.start(hwnd_, paths::matches(cfg_), &hub_.transfers());
  after_.set_highlights(cfg_.highlight_pre_s, cfg_.highlight_post_s);
  after_.start(hwnd_, WM_AFTER, packs_.get(), paths::matches(cfg_));
  hub_.refresh();
  archive_.start(hwnd_, cfg_);
  updater_.start(hwnd_, cfg_.auto_update && this_build().build > 0);
  if (!updated_.empty() && start_in_tray) notify(L"Lobby Tapes is updated to build " + std::to_wstring(this_build().build), widen(updated_));
  // Game packs that need setting up before their game starts (CS2's cfg file).
  if (std::any_of(cfg_.games.begin(), cfg_.games.end(), [](auto& g) { return g.id == "cs2" && g.enabled; }))
    if (auto msg = guarded("setting up game packs", [] { return prepare_packs(); }, std::wstring()); !msg.empty())
      notify(L"Counter-Strike 2 is ready", msg);

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  bench_cancel_ = true;
  if (rec_ && rec_->recording()) stop_recording("app closing");
  updater_.stop();
  after_.stop();
  packs_->stop();
  themes_->stop();
  ui::backdrop().stop();
  ui::ambience().stop();
  sync_.stop();
  hub_.stop();
  archive_.stop();
  while (finishing_ > 0 || picturing_ > 0) Sleep(100);
  while (benching_) Sleep(20);        // the PC test stops at once and removes its file
  Shell_NotifyIconW(NIM_DELETE, &nid_);
  return 0;
}

LRESULT CALLBACK App::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<App*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (self && self->hwnd_ == h)
    return guarded("main window", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
  return DefWindowProcW(h, m, wp, lp);
}

LRESULT App::handle(UINT m, WPARAM wp, LPARAM lp) {
  static const UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
  if (m == taskbar_created) { tray_add(); return 0; }  // Explorer restarted
  switch (m) {
    case WM_TIMER:
      if (wp == TIMER_DETECT) detect();
      if (wp == TIMER_STATUS) update_status();
      if (wp == TIMER_SERVER) { check_server(); packs_->look(); themes_->look(); }
      if (wp == TIMER_AFTER_SPLASH) {
        KillTimer(hwnd_, TIMER_AFTER_SPLASH);
        if (!cfg_.welcome_done) {
          open_setup();  // it opens the Library when it's done
        } else {
          library_.show();
          ask_for_theme();
          if (!online()) {  // it needs none: only the crew and updates do
            log_info("no internet");
            library_.say(L"No internet. Recording and your own videos work as always.");
          }
          if (!updated_.empty()) notify(L"Lobby Tapes is updated to build " + std::to_wstring(this_build().build), widen(updated_));
          else
            notify(L"Lobby Tapes is running",
                   L"It records League and CS2 automatically and stays in the tray (next to the clock) when you close this window.");
        }
      }
      return 0;
    case WM_HOTKEY:
      if (wp == HK_MARKER) add_manual_marker();
      if (wp == HK_TOGGLE) {
        if (rec_ && rec_->recording()) { ignore_pid_ = current_.pid; stop_recording("hotkey"); }
        else { paused_ = !paused_; ignore_pid_ = 0; notify(L"Lobby Tapes", paused_ ? L"Auto-recording paused" : L"Auto-recording on"); }
        tray_update();
      }
      if (wp == HK_LIBRARY) open_library();
      return 0;
    case WM_TRAY:
      if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == NIN_SELECT) open_library();
      if (LOWORD(lp) == NIN_BALLOONUSERCLICK) {
        if (!note_match_.empty()) {
          just_played_ = note_match_;
          just_played_at_ = steady_ms();
        }
        open_library();
      }
      if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) tray_menu();
      return 0;
    case WM_MARKER: on_marker(reinterpret_cast<Marker*>(lp)); return 0;
    case WM_ARCHIVE_MOVED: library_.refresh(); return 0;
    case WM_AFTER: {
      std::unique_ptr<std::wstring> t(reinterpret_cast<std::wstring*>(lp));
      packs_->heard_now("deadlock");
      library_.refresh();
      sync_.wake();  // the crew hears about it too
      if (t && !t->empty()) notify(L"Your Deadlock moments are in", *t);
      return 0;
    }
    case WM_THEMES:
      themes_changed();
      ask_for_theme();
      return 0;
    case WM_LOOK:
      library_.picture_moved();
      return 0;
    case WM_PACKS:
      packs_view_.changed();
      if (const bool has = packs_->pack("deadlock").has_value(); has != std::exchange(has_deadlock_, has) && has) after_.wake();
      show_offer();
      return 0;
    case WM_ARCHIVE_NOTE: {
      std::unique_ptr<std::wstring> t(reinterpret_cast<std::wstring*>(lp));
      if (t) notify(L"Lobby Tapes storage", *t);
      library_.refresh();
      return 0;
    }
    case WM_FINISHED: {
      std::unique_ptr<Session> s(reinterpret_cast<Session*>(lp));
      if (s) {
        int hl = (int)s->highlights.size();
        notify(L"Saved " + widen(s->game_name),
               widen(format_duration(s->duration_ms())) + L" \u00b7 " + std::to_wstring(s->markers.size()) + L" markers \u00b7 " +
                   std::to_wstring(hl) + L" highlights\nReady to watch: click here");
        note_match_ = just_played_ = s->id;
        just_played_at_ = steady_ms();
      }
      library_.refresh();
      tray_update();
      sync_.wake();  // make and send the multi-cam copy
      archive_.wake();  // over the storage cap now?
      after_.wake();
      if (s) show_offer();
      return 0;
    }
    case WM_SERVER: {
      std::unique_ptr<ServerState> st(reinterpret_cast<ServerState*>(lp));
      if (st) server_ = *st;
      update_status();
      return 0;
    }
    case WM_BENCH: {
      std::unique_ptr<ui::BenchView> v(reinterpret_cast<ui::BenchView*>(lp));
      if (!v) return 0;
      setup_.set_bench(*v);
      if (!setup_.open() || v->state != ui::BenchView::Running) settings_.set_bench(*v);
      return 0;
    }
    case WM_UPDATE: update_updates(); return 0;
    case WM_SHOW_LIBRARY:
      if (const auto last = update::last_attempt(); last.build > this_build().build && last.tries > attempt_.tries) {  // its setup came back without closing this copy
        log_warn("build {} didn't get in (tried {} times)", last.build, last.tries);
        attempt_ = last;
      }
      if (!wp) open_library();
      return 0;
    case WM_SYNC_SIGNIN:  // joined, but the password isn't here or no longer works
      hub_.refresh();
      if (!std::exchange(told_signin_, true)) notify(L"Sign in to your crew", L"Open Crew in Lobby Tapes and type your password, so your games can be shared.");
      return 0;
    case WM_SYNC_CREW: hub_.refresh(); return 0;
    case WM_SYNC_STATUS: update_status(); return 0;
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case MENU_LIBRARY: open_library(); break;
        case MENU_CREW: library_.show_crew(); break;
        case MENU_MARK: add_manual_marker(); break;
        case MENU_PAUSE:
          if (rec_ && rec_->recording()) { ignore_pid_ = current_.pid; stop_recording("menu"); }
          else { paused_ = !paused_; ignore_pid_ = 0; }
          tray_update();
          break;
        case MENU_RECORDINGS:
          ShellExecuteW(nullptr, L"open", paths::recordings(cfg_).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
          break;
        case MENU_ABOUT: about(); break;
        case MENU_SETTINGS: open_settings(); break;
        case MENU_NEVER: never_record_current(); break;
        case MENU_UPDATE: install_update(!IsWindowVisible(library_.hwnd())); break;
        case MENU_QUIT: DestroyWindow(hwnd_); break;
      }
      return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

void App::tray_add() {
  nid_ = {};
  nid_.cbSize = sizeof(nid_);
  nid_.hWnd = hwnd_;
  nid_.uID = 1;
  nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  nid_.uCallbackMessage = WM_TRAY;
  nid_.hIcon = tray_icon_ = ui::make_tray_icon(tray_state_, GetSystemMetrics(SM_CXSMICON));
  wcsncpy(nid_.szTip, (L"Lobby Tapes " + build_text_).c_str(), std::size(nid_.szTip) - 1);
  Shell_NotifyIconW(NIM_ADD, &nid_);
  nid_.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &nid_);
}

void App::tray_update() {
  ui::TrayState st = ui::TrayState::Idle;
  std::wstring tip = L"Lobby Tapes " + build_text_ + L"\n";
  if (rec_ && rec_->recording()) { st = ui::TrayState::Recording; tip += L"Recording " + widen(current_.game ? current_.game->name : ""); }
  else if (finishing_ > 0) { st = ui::TrayState::Working; tip += L"Saving recording\u2026"; }
  else if (server_.mismatch) { st = ui::TrayState::Attention; tip += L"Server is on a different build"; }
  else if (paused_) { st = ui::TrayState::Paused; tip += L"Auto-recording paused"; }
  else tip += L"Watching for games";
  if (st != tray_state_) {
    tray_state_ = st;
    HICON old = tray_icon_;
    nid_.hIcon = tray_icon_ = ui::make_tray_icon(st, GetSystemMetrics(SM_CXSMICON));
    if (old) DestroyIcon(old);
  }
  nid_.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  wcsncpy(nid_.szTip, tip.c_str(), std::size(nid_.szTip) - 1);
  Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void App::tray_menu() {
  HMENU m = CreatePopupMenu();
  const bool recording = rec_ && rec_->recording();
  AppendMenuW(m, MF_STRING | MF_DISABLED, 0, (L"Lobby Tapes " + build_text_).c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, MENU_LIBRARY, L"Open Library");
  AppendMenuW(m, MF_STRING | (recording ? 0 : MF_GRAYED), MENU_MARK, (L"Add marker\t" + widen(cfg_.hotkey_marker)).c_str());
  AppendMenuW(m, MF_STRING, MENU_PAUSE,
              recording ? L"Stop this recording" : paused_ ? L"Resume auto-recording" : L"Pause auto-recording");
  if (recording && current_.game == &other_)
    AppendMenuW(m, MF_STRING, MENU_NEVER, (L"Never record " + widen(other_.name)).c_str());
  AppendMenuW(m, MF_STRING, MENU_CREW, server_.configured ? L"Crew" : L"Connect with your crew\u2026");
  AppendMenuW(m, MF_STRING, MENU_RECORDINGS, L"Open recordings folder");
  AppendMenuW(m, MF_STRING, MENU_SETTINGS, L"Settings…");
  AppendMenuW(m, MF_STRING, MENU_ABOUT, L"About");
  if (updater_.ready() && can_restart()) AppendMenuW(m, MF_STRING, MENU_UPDATE, L"Restart to update");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, MENU_QUIT, L"Quit");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd_);
  TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
  DestroyMenu(m);
}

void App::notify(const std::wstring& title, const std::wstring& text) {
  note_match_.clear();
  NOTIFYICONDATAW n = nid_;
  n.uFlags = NIF_INFO;
  n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON | NIIF_NOSOUND;
  n.hBalloonIcon = ui::make_app_icon(GetSystemMetrics(SM_CXICON));
  wcsncpy(n.szInfoTitle, title.c_str(), std::size(n.szInfoTitle) - 1);
  wcsncpy(n.szInfo, text.c_str(), std::size(n.szInfo) - 1);
  Shell_NotifyIconW(NIM_MODIFY, &n);
  DestroyIcon(n.hBalloonIcon);
}

// A game that's open but isn't recorded: you paused, stopped it by hand, or turned it off. The app stays silent for it all the same.
bool App::quiet_game() {
  if (!IsWindowVisible(library_.hwnd())) return false;  // nothing to hear then
  if (ignore_pid_ && find_pid_alive(ignore_pid_)) return true;
  for (const auto& g : cfg_.games)
    if (!g.process.empty())
      if (const DWORD pid = find_pid(g.process); pid && main_window_of(pid)) return true;
  return false;
}

void App::detect() {
  if (rec_ && rec_->recording()) {
    // Stop when the game exits (or its window goes away for good).
    if (game_proc_ && WaitForSingleObject(game_proc_, 0) == WAIT_OBJECT_0) stop_recording("game closed");
    else if (!IsWindow(current_.hwnd)) stop_recording("game window closed");
    else if (adapter_ && adapter_->records_per_match() && adapter_->match_over()) stop_recording("match over");
    return;
  }
  if (watch_ && !find_pid_alive(watch_pid_)) {
    watch_->stop();
    watch_.reset();
    watch_name_.clear();
    update_status();
  }
  if (paused_) return;
  // A game the user stopped by hand records again from its next launch.
  if (ignore_pid_ && !find_pid_alive(ignore_pid_)) ignore_pid_ = 0;
  for (const auto& g : cfg_.games) {
    if (!g.enabled || g.process.empty()) continue;
    DWORD pid = find_pid(g.process);
    if (!pid) continue;
    if (pid == ignore_pid_) continue;
    HWND h = main_window_of(pid);
    if (!h || IsIconic(h)) continue;
    RECT r;
    GetClientRect(h, &r);
    if (r.right < 640 || r.bottom < 360) continue;  // splash or loading stub
    if (pack_records_per_match(g.id)) {
      // Wait in the menus; record from the moment a map loads.
      if (!watch_ || watch_pid_ != pid) {
        if (watch_) watch_->stop();
        watch_ = make_adapter(g.id);
        watch_->start([] { return int64_t{0}; }, {}, {});
        watch_pid_ = pid;
        watch_name_ = widen(g.name);
        watch_since_ = steady_ms();
        log_info("{} is open: waiting for a match", g.name);
        update_status();
      }
      // No game state after a minute (the game was already running when its
      // config file went in): record the whole session instead.
      const bool silent = !watch_->connected() && steady_ms() - watch_since_ > 60'000;
      if (!watch_->in_match() && !silent) return;
      if (silent) log_warn("{}: no game state yet, recording without match detection", g.name);
      watch_->stop();
      watch_.reset();
      watch_name_.clear();
    }
    start_recording({&g, pid, h});
    return;
  }
  // Any other game: full-screen, drawing in 3D, seen on 3 checks in a row
  // (so alt-tabbing through a video or a loading screen doesn't count).
  auto og = foreground_game(cfg_, [this](const std::string& exe, const std::string& title, const std::string& name) { return packs_->for_game(exe, title, name).has_value(); });
  auto pack = og ? packs_->for_game(og->exe, og->title, og->name) : std::nullopt;
  if (!og || og->pid == ignore_pid_ || (!cfg_.record_other_games && !pack)) {
    other_pid_ = 0;
    other_seen_ = 0;
    return;
  }
  if (og->pid != other_pid_) {
    other_pid_ = og->pid;
    other_seen_ = 0;
  }
  if (++other_seen_ < 3) return;
  // Minecraft runs in Java's program, which has a name of its own.
  if (pack && std::any_of(pack->runs.begin(), pack->runs.end(), [&](auto& r) { return !r.title.empty() && to_lower(r.exe) == to_lower(og->exe); })) {
    og->name = pack->name;
    og->id = games::slug(og->name);
  }
  if (pack) {
    packs_->seen(pack->id, og->path);
    if (packs_->switch_on(*pack)) notify(widen(pack->name) + L" is set up", L"Close the game and start it again once, and its moments come by themselves.");
    // One recording for each match: wait in the menus, like Counter-Strike 2.
    if (pack->split) {
      if (!watch_ || watch_pid_ != og->pid) {
        if (watch_) watch_->stop();
        watch_ = packs_->connect(*pack);
        watch_->start([] { return int64_t{0}; }, {}, {});
        watch_pid_ = og->pid;
        watch_name_ = widen(og->name);
        watch_since_ = steady_ms();
        update_status();
      }
      const bool silent = !watch_->connected() && steady_ms() - watch_since_ > 60'000;
      if (!watch_->in_match() && !silent) return;
      watch_->stop();
      watch_.reset();
      watch_name_.clear();
    }
  }
  other_ = GameEntry{og->id, og->name, og->exe, true};
  played_ = {og->exe, og->title, og->name};
  pack_ = std::move(pack);
  log_info("recording {}: {} ({})", pack_ ? "with the pack " + pack_->id : "a game without a game pack", og->name, og->exe);
  other_seen_ = 0;
  start_recording({&other_, og->pid, og->hwnd});
}

void App::never_record_current() {
  if (!rec_ || current_.game != &other_) return;
  cfg_.ignored_processes.push_back(other_.process);
  save_config(paths::config_file(), cfg_);
  settings_.set_cfg(cfg_);
  ignore_pid_ = current_.pid;
  notify(L"Won't record " + widen(other_.name), L"You can allow it again in Settings \u203a Games.");
  stop_recording("never record this game");
}

void App::start_recording(const Found& f) {
  bench_cancel_ = true;  // a game started: the PC test makes way
  rec_ = std::make_unique<Recorder>();
  std::string err;
  if (!rec_->start({*f.game, f.hwnd, f.pid}, cfg_, &err)) {
    log_error("could not start recording {}: {}", f.game->name, err);
    notify(L"Couldn't record " + widen(f.game->name), widen(err));
    rec_.reset();
    ignore_pid_ = f.pid;  // don't retry every second
    return;
  }
  current_ = f;
  game_proc_ = OpenProcess(SYNCHRONIZE, FALSE, f.pid);
  archive_.set_in_game(true);  // never compress while you play
  library_.stop_playback();
  adapter_ = make_adapter(f.game->id);
  if (!adapter_ && pack_ && f.game == &other_) {
    if (pack_->after.empty()) adapter_ = packs_->connect(*pack_);
    else if (const auto me = AfterMatch::steam_account()) rec_->set_extra("after", {{"account", me}});  // who played, for later
    rec_->set_extra("pack", {{"id", pack_->id}, {"version", pack_->version}});
  }
  if (adapter_) {
    Recorder* r = rec_.get();
    HWND w = hwnd_;
    adapter_->start([r] { return r->elapsed_ms(); },
                   [r, w](const Marker& m) {
                     r->add_marker(m);
                     PostMessageW(w, WM_MARKER, 0, reinterpret_cast<LPARAM>(new Marker(m)));
                   },
                   [r](const nlohmann::json& st) { r->set_extra("stats", st); });
  }
  notify(L"Recording " + widen(f.game->name), L"Press " + widen(cfg_.hotkey_marker) + L" to mark a moment.");
  tray_update();
  update_status();
}

void App::stop_recording(const char* why) {
  if (!rec_) return;
  log_info("stopping recording: {}", why);
  archive_.set_in_game(false);
  if (adapter_) adapter_->stop();
  if (adapter_ && pack_ && current_.game == &other_ && adapter_->connected()) packs_->heard_now(pack_->id);
  adapter_.reset();
  pack_.reset();
  if (game_proc_) CloseHandle(game_proc_);
  game_proc_ = nullptr;
  ++finishing_;
  // Stopping writes the end of the file: off the UI thread.
  background([this, r = std::shared_ptr<Recorder>(std::move(rec_))] {
    Session* s = guarded("finishing the recording", [&] { return new Session(r->stop()); }, (Session*)nullptr);
    if (s) ++picturing_;  // first: there's no moment in between where the app looks idle
    --finishing_;
    const Session copy = s ? *s : Session{};
    PostMessageW(hwnd_, WM_FINISHED, 0, reinterpret_cast<LPARAM>(s));  // it can be watched from here on
    if (!s) return;
    guarded("pictures of the recording", [&] {
      for (auto& f : copy.files) ui::audio_streams_by_sound(r->folder() / widen(f.name));  // so that play starts at once
      make_pictures(r->folder(), copy);
    });
    --picturing_;
    PostMessageW(hwnd_, WM_ARCHIVE_MOVED, 0, 0);  // show them
  });
  tray_update();
  update_status();
}

void App::add_manual_marker() {
  if (!rec_ || !rec_->recording()) return;
  Marker m;
  m.time_ms = rec_->elapsed_ms();
  m.source = MarkerSource::Manual;
  m.label = "Marked";
  m.weight = "high";  // you asked for it: always make a highlight
  rec_->add_marker(m);
  on_marker(new Marker(m));
}

void App::on_marker(Marker* raw) {
  std::unique_ptr<Marker> m(raw);
  if (!m) return;
  log_info("marker {} at {}", m->label, format_duration(m->time_ms));
  // Badge for markers that make a highlight; deaths and assists are saved quietly.
  if (m->weight != "high" || !cfg_.badge_enabled) {
    if (m->weight == "high" && cfg_.badge_sound) badge_.play_chime(true);
    return;
  }
  const bool manual = m->source == MarkerSource::Manual;
  badge_.show(current_.hwnd, manual ? L"Marked" : widen(m->label),
              (manual ? L"Saved as a highlight \u00b7 " : L"Highlight \u00b7 ") + widen(format_duration(m->time_ms)),
              cfg_.badge_sound, !manual);
}

void App::update_presence() {
  std::string state = "idle", key;
  if (rec_ && rec_->recording()) {
    state = "in_game";
    if (adapter_) {
      if (auto mk = adapter_->match_key(); !mk.empty()) rec_->set_extra("match_key", mk);
      key = adapter_->presence_key();
    }
  } else if (find_pid("LeagueClientUx.exe")) {
    state = "queue";  // in the League client: lobby, queue or champ select
  }
  const bool playing = current_.game && state == "in_game";
  sync_.set_presence(state, playing ? current_.game->id : "", playing ? current_.game->name : "", key);
  hub_.set_in_game(state == "in_game");
}

// Joined a crew, signed in or out, or left: everything that talks to the server starts over.
void App::account_changed() {
  told_signin_ = false;
  server_ = load_server_state();
  sync_.signed_in();
  check_server();
  update_status();
}

void App::update_status() {
  update_presence();
  ui::LibraryStatus st;
  if (rec_ && rec_->recording()) {
    st.recording = L"\u25cf " + widen(rec_->status_line());
    if (adapter_)
      st.recording += adapter_->connected() ? L" \u00b7 " + adapter_->short_name() + L" events on"
                                            : L" \u00b7 waiting for " + adapter_->short_name() + L" events";
    else if (pack_ && !pack_->after.empty()) st.recording += L" \u00b7 its moments come after the match";
  } else if (finishing_ > 0) st.recording = L"Saving recording\u2026";
  else if (paused_) st.recording = L"Auto-recording paused";
  else if (watch_) st.recording = watch_name_ + L" is open \u00b7 recording starts with your next match";
  else st.recording = L"Watching for games";
  if (!(rec_ && rec_->recording()))
    if (auto a = archive_.status(); !a.empty()) st.recording += L" \u00b7 " + widen(a);
  st.server = widen(server_.summary());
  if (auto sy = sync_.status(); !sy.empty() && server_.configured) st.server += L" \u00b7 " + widen(sy);
  st.server_mismatch = server_.mismatch;
  st.is_recording = rec_ && rec_->recording();
  st.update_ready = updater_.ready() && can_restart();
  library_.set_status(st);
  settings_.set_server_text(st.server, server_.configured);
  crew_.set_server(st.server, server_.mismatch);
  follow_lan();
  setup_.set_crew(server_.configured ? widen(hub_.data().group.empty() ? "your crew" : hub_.data().group) : L"");
  tray_update();
  update_updates();
}

// The server is on this network and in LAN Mode: say so on the Crew screen, once for each party.
// A game, the first setup, a video or a clip in the making go first: then right after it.
void App::follow_lan() {
  const auto lan = sync_.lan();
  crew_.set_lan({lan.on, lan.party != 0, lan.waiting, lan.waiting_bytes});
  if (!welcome_to_lan(cfg_.lan_told, lan.on, lan.party, false)) return;
  const bool looking = GetForegroundWindow() == library_.hwnd();
  if (library_.busy()) {
    if (looking && std::exchange(lan_said_, lan.party) != lan.party) library_.say(L"You are now in LAN Mode");
    return;
  }
  const bool playing = (rec_ && rec_->recording()) || finishing_ > 0 || watch_;
  if (setup_.open() || (!looking && (playing || game_running(cfg_)))) return;
  log_info("LAN Mode: showing the Crew screen");
  cfg_.lan_told = lan.party;
  save_config(paths::config_file(), cfg_);
  settings_.set_cfg(cfg_);  // it saves its own copy: this has to be in it
  library_.show_crew();
}

bool App::can_restart() const { return !(rec_ && rec_->recording()) && finishing_ == 0 && picturing_ == 0 && !benching_; }

bool App::nobody_uses_it() {
  if (!can_restart() || watch_ || IsWindowVisible(library_.hwnd()) || setup_.open()) return false;
  if (hub_.transfers().active() > 0 || archive_.status().rfind("Compressing ", 0) == 0) return false;
  LASTINPUTINFO li{sizeof(li)};
  if (!GetLastInputInfo(&li) || GetTickCount() - li.dwTime < (update::testing() ? 3'000u : 5 * 60'000u)) return false;
  return !game_running(cfg_);
}

void App::install_update(bool in_tray) {
  const auto u = updater_.ready();
  if (!u || !can_restart()) return;
  // Its setup asks this copy to quit, like the tray's Quit does, and opens the new one.
  if (!update::start_install(*u, in_tray, false)) updater_.lost();
}

// Every second and when something changed: what the About page says, and installing while nobody is here.
void App::update_updates() {
  updater_.set_in_game((rec_ && rec_->recording()) || watch_ || screen_taken());
  setup_.set_in_game((rec_ && rec_->recording()) || watch_);
  after_.set_in_game((rec_ && rec_->recording()) || watch_);
  library_.set_in_game((rec_ && rec_->recording()) || watch_ || quiet_game());
  const auto st = updater_.state();
  using S = Updater::State;
  std::string text = st.text();
  if (st.what == S::Ready && attempt_.build == st.build) text = std::format("Build {} didn't get in last time. You can try it again here.", st.build);
  settings_.set_update(widen(text), st.what == S::Ready, st.what == S::Looking || st.what == S::Getting);
  if (st.what != S::Ready || !cfg_.auto_update || !nobody_uses_it()) { unused_since_ = 0; return; }
  if (!unused_since_) unused_since_ = GetTickCount64();
  if (GetTickCount64() - unused_since_ < (update::testing() ? 3'000u : 60'000u)) return;
  unused_since_ = 0;
  auto a = update::last_attempt();
  if (may_install_by_itself(a, st.build)) install_update(true);
}

// ---------------------------------------------------------------- themes

void App::wear_theme(const std::string& id, bool with_light) {
  ui::Wear w;
  if (id != "low") {
    const auto t = themes_->item(id);
    if (!t || !t->shows) {  // nothing of it is here yet: the app's own look until it is
      if (t || themes_->error().empty()) themes_->get(id);
      if (ui::worn().id != "low") ui::wear({}, with_light);
      return;
    }
    w = {id, t->folder, t->colours, t->moves, t->sounds};
    if (!t->whole) themes_->get(id);
  }
  worn_files_ = id == "low" ? 0 : themes_->item(id)->pages;
  ui::wear(w, with_light);
}

void App::themes_changed() {
  std::vector<ui::LibraryWindow::ThemeCard> cards;
  std::wstring text;
  for (auto& t : themes_->list()) {
    if (!t.shows && !t.needs_app) continue;  // without its picture there's nothing to pick
    cards.push_back({t.id, widen(t.name), widen(t.line), t.folder / L"library.jpg", t.whole, t.busy, t.needs_app, t.percent, widen(t.error)});
    if (t.id == cfg_.theme && cfg_.theme_picked) text = widen(t.name) + L": " + widen(t.line) + L"." + (t.busy ? std::format(L" Getting it: {}%", t.percent) : L"");
    if (ui::worn().id == t.id) ui::worn_more(t.moves, t.sounds);
    if (ui::worn().id == t.id && t.pages != worn_files_) {  // more of it is here: the pictures start to move
      worn_files_ = t.pages;
      ui::backdrop().refresh();
    }
  }
  cards.push_back({"low", L"Low performance", L"Nothing moves, all power for your game", {}, true, false, false, 100, {}});
  library_.set_themes(std::move(cards));
  settings_.set_theme_text(text);
  // The one that will be picked from the start comes ahead of time, so it moves at once.
  if (!cfg_.theme_picked && cfg_.theme != "low" && !(rec_ && rec_->recording()))
    if (const auto t = themes_->item(cfg_.theme); t && t->shows && !t->whole && !t->busy && !t->needs_app && t->error.empty()) themes_->get(cfg_.theme);
  // Chosen before, and only now its first picture is here.
  if (cfg_.theme_picked && !library_.picking() && ui::worn().id != cfg_.theme)
    if (const auto t = themes_->item(cfg_.theme); t && t->shows) wear_theme(cfg_.theme, false);
}

void App::pick_theme(bool first) {
  const bool slow = !cfg_.theme_picked && cfg_.theme == "low";  // that's what the test, or a look at the graphics card, came to
  library_.pick_look(first, slow, cfg_.theme_picked ? ui::worn().id : first ? std::string() : std::string("low"));
}

void App::ask_for_theme(bool after_setup) {
  if ((cfg_.theme_picked && !after_setup) || !cfg_.welcome_done || setup_.in_the_way() || library_.picking() || (!library_.at_home() && !after_setup)) return;
  if (!IsWindowVisible(library_.hwnd()) || IsIconic(library_.hwnd()) || (rec_ && rec_->recording()) || watch_) return;
  const auto l = themes_->list();
  if (std::none_of(l.begin(), l.end(), [](auto& t) { return t.shows && !t.needs_app; })) return;
  pick_theme(true);
}

void App::open_setup() {
  setup_.set_crew(server_.configured ? widen(hub_.data().group.empty() ? "your crew" : hub_.data().group) : L"");
  ShowWindow(library_.hwnd(), SW_HIDE);
  setup_.show(cfg_);
}

void App::open_library() {
  if (setup_.open()) setup_.show(cfg_);
  else {
    // Straight after a game that's what you want to see.
    if (!just_played_.empty() && steady_ms() - just_played_at_ < 15 * 60'000) library_.open_match(just_played_);
    just_played_.clear();
    library_.show();
    ask_for_theme();
  }
}

void App::open_settings(int page) {
  settings_.show(cfg_, page);
  library_.show();
  library_.show_settings_page();
}

// Settings saved: take them on now where we can. A recording in progress
// keeps its own copy; new quality settings apply from the next game.
void App::apply_settings(const Config& c) {
  const bool hotkeys_changed = c.hotkey_marker != cfg_.hotkey_marker || c.hotkey_toggle != cfg_.hotkey_toggle ||
                               c.hotkey_library != cfg_.hotkey_library;
  const bool dir_changed = paths::recordings(c) != paths::recordings(cfg_), archive_changed = c.archive_dir != cfg_.archive_dir;
  cfg_ = c;
  ui::backdrop().set_calm(!cfg_.animations);
  ui::ambience().set(cfg_.sounds, cfg_.sound_volume);
  updater_.set_by_itself(cfg_.auto_update && this_build().build > 0);
  if (hotkeys_changed) {
    UnregisterHotKey(hwnd_, HK_MARKER);
    UnregisterHotKey(hwnd_, HK_TOGGLE);
    UnregisterHotKey(hwnd_, HK_LIBRARY);
    bool ok = register_hotkey(hwnd_, HK_MARKER, cfg_.hotkey_marker);
    ok &= register_hotkey(hwnd_, HK_TOGGLE, cfg_.hotkey_toggle);
    ok &= register_hotkey(hwnd_, HK_LIBRARY, cfg_.hotkey_library);
    if (!ok) notify(L"Hotkey not available", L"Another app is using one of those keys. Try a different combination.");
  }
  library_.set_archive_dir(paths::archive(cfg_).wstring());
  library_.set_storage_cap(storage_limit_gb(cfg_));
  library_.set_mic_mono(cfg_.mic_mono);
  if (dir_changed) {
    std::error_code ec;
    fs::create_directories(paths::recordings(cfg_), ec);
    library_.set_recordings_dir(paths::recordings(cfg_).wstring());
  }
  if (dir_changed || archive_changed) sync_.set_folders(paths::matches(cfg_)), after_.set_folders(paths::matches(cfg_));
  after_.set_highlights(cfg_.highlight_pre_s, cfg_.highlight_post_s);
  if (archive_changed && !dir_changed) library_.refresh();
  archive_.set_config(cfg_);
  log_info("settings saved");
}

void App::selftest_from_ui() {
  background([this] {
    const int failed = guarded("self-test", [] { return run_selftest(SelftestKind::Quiet); }, 1);
    std::wstring msg = failed == 0 ? L"All required checks passed. This PC is ready to record."
                                   : L"Some checks failed. The details are in lobbytapes.log (Settings › About › Open logs).";
    MessageBoxW(settings_.hwnd(), msg.c_str(), L"Lobby Tapes self-test", failed ? MB_ICONWARNING : MB_ICONINFORMATION);
  });
}

// The PC test, asked for in Settings. Works on a thread of its own and reports by message.
void App::start_benchmark(const Config* with) {
  auto post = [w = hwnd_](ui::BenchView v) {
    auto* p = new ui::BenchView(std::move(v));
    if (!PostMessageW(w, WM_BENCH, 0, reinterpret_cast<LPARAM>(p))) delete p;
  };
  if (rec_ && rec_->recording()) {
    BenchResult busy;
    busy.error = "A game is being recorded right now";
    post({ui::BenchView::Done, 1, L"", busy});
    return;
  }
  if (benching_.exchange(true)) return;
  bench_cancel_ = false;
  post({ui::BenchView::Running, 0, L"Getting ready", {}});
  background([this, post, cfg = with ? *with : cfg_, mon = MonitorFromWindow(setup_.open() ? setup_.hwnd() : library_.hwnd(), MONITOR_DEFAULTTOPRIMARY)] {
    guarded("PC test", [&] {
      BenchResult part;  // what's known so far, for the first setup's list
      BenchOptions opt;
      opt.on_part = [&](const BenchResult& p) { part = p; };
      const BenchResult r = run_benchmark(
          cfg, mon, [&](double done, const std::string& t) { post({ui::BenchView::Running, done, widen(t), part}); }, &bench_cancel_, opt);
      save_benchmark(r);
      post({ui::BenchView::Done, 1, L"", r});
    });
    benching_ = false;
  });
}

void App::about() {
  std::wstring msg = L"Lobby Tapes\n" + widen(version_shown()) + L"\n\nFFmpeg " + widen(av_version_info()) +
                     L"\nRecordings: " + paths::recordings(cfg_).wstring() + L"\nLogs: " + paths::logs().wstring() +
                     L"\n\n" + widen(server_.summary());
  MessageBoxW(nullptr, msg.c_str(), L"About Lobby Tapes", MB_OK | MB_ICONINFORMATION);
}

void App::import_setup() {
  wchar_t file[MAX_PATH] = {};
  OPENFILENAMEW of{sizeof(of)};
  of.hwndOwner = library_.hwnd();
  of.lpstrFilter = L"Lobby Tapes setup file (*.gl-cert)\0*.gl-cert\0All files\0*.*\0";
  of.lpstrFile = file;
  of.nMaxFile = MAX_PATH;
  of.Flags = OFN_FILEMUSTEXIST;
  if (!GetOpenFileNameW(&of)) return;
  std::string err;
  if (!import_setup_file(file, &err)) {
    MessageBoxW(nullptr, widen(err).c_str(), L"Lobby Tapes", MB_OK | MB_ICONWARNING);
    return;
  }
  account_changed();
  hub_.refresh();
  library_.show_crew();  // asks for the user name and password that came with it
}

void App::check_server() {
  if (server_checking_.exchange(true)) return;
  background([this] {
    auto* st = new ServerState(load_server_state());
    guarded("checking Crew Clips", [&] { refresh_server_state(*st); });
    server_checking_ = false;
    PostMessageW(hwnd_, WM_SERVER, 0, reinterpret_cast<LPARAM>(st));
  });
}

void attach_console() {
  if (AttachConsole(ATTACH_PARENT_PROCESS)) {
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
  }
}

}  // namespace
}  // namespace gl

// "d3d11.dll +0x1234" for an address; for our own code also the address addr2line wants.
static std::string where_is(uintptr_t at) {
  if (!at) return "nowhere (a call to nothing)";
  HMODULE mod = nullptr;
  wchar_t name[MAX_PATH] = L"?";
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at), &mod))
    GetModuleFileNameW(mod, name, MAX_PATH);
  const uintptr_t off = at - reinterpret_cast<uintptr_t>(mod);
  std::string s = std::format("{} +0x{:x}", gl::narrow(gl::fs::path(name).filename().wstring()), off);
  if (mod && mod == GetModuleHandleW(nullptr)) s += std::format(" = 0x{:x}", 0x140000000ull + off);
  return s;
}

// Who called whom, up to the place it went wrong.
static std::string way_there(CONTEXT c) {
  std::string s;
  for (int i = 0; i < 24 && (c.Rip || i == 0); ++i) {
    s += std::format("  {}\n", where_is(c.Rip));
    DWORD64 base = 0, frame = 0;
    void* data = nullptr;
    if (auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) {
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
    } else {  // a function without a frame, or a call to nowhere: the way back is on top of the stack
      DWORD64 back = 0;
      SIZE_T got = 0;
      if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(c.Rsp), &back, sizeof(back), &got)) break;
      c.Rip = back;
      c.Rsp += 8;
    }
  }
  return s;
}

// Writes crash.log (exception, where it happened, how it got there) so a crash on someone's PC
// can be traced: addr2line -e LobbyTapes.dbg <address>.
static LONG WINAPI on_crash(EXCEPTION_POINTERS* e) {
  using namespace gl;
  auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  auto at = reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress);
  HMODULE mod = nullptr;
  wchar_t modname[MAX_PATH] = L"?";
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(at), &mod))
    GetModuleFileNameW(mod, modname, MAX_PATH);
  const uintptr_t mbase = reinterpret_cast<uintptr_t>(mod);
  std::string msg = std::format(
      "Lobby Tapes {} crashed\nexception 0x{:08X} in {} at +0x{:x}\naddr2line address (LobbyTapes.exe only): 0x{:x}\n",
      version_full(), (unsigned)e->ExceptionRecord->ExceptionCode, narrow(fs::path(modname).filename().wstring()),
      at - (mod ? mbase : base), 0x140000000ull + (at - base));
  atomic_write(paths::logs() / L"crash.log", msg);  // first what's certain
  msg += "the way there:\n" + way_there(*e->ContextRecord);
  log_error("{}", msg);
  atomic_write(paths::logs() / L"crash.log", msg);
  Log::shutdown();
  return EXCEPTION_EXECUTE_HANDLER;
}

// std::terminate (an exception nobody caught, often in a worker thread):
// record what it was before the runtime aborts with exit code 3.
static void on_terminate() {
  using namespace gl;
  std::string what = "unknown";
  if (auto ex = std::current_exception()) {
    try { std::rethrow_exception(ex); }
    catch (const std::exception& e) { what = std::string(typeid(e).name()) + ": " + e.what(); }
    catch (...) { what = "non-standard exception"; }
  } else {
    what = "terminate without an exception (a joinable std::thread destroyed?)";
  }
  std::string msg = std::format("Lobby Tapes {} stopped: uncaught {}\n", version_full(), what);
  log_error("{}", msg);
  atomic_write(paths::logs() / L"crash.log", msg);
  Log::shutdown();
  std::_Exit(3);
}

// Closes a running copy, found by its main window, the way the tray's Quit does, so a recording in
// progress is finished properly. True when none is left.
static bool quit_running(const wchar_t* window_class) {
  using namespace gl;
  HWND w = FindWindowW(window_class, nullptr);
  if (!w) return true;
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
  PostMessageW(w, WM_COMMAND, MENU_QUIT, 0);
  const DWORD r = p ? WaitForSingleObject(p, 60'000) : WAIT_FAILED;
  if (p) CloseHandle(p);
  return r == WAIT_OBJECT_0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  using namespace gl;
  SetUnhandledExceptionFilter(on_crash);
  std::set_terminate(on_terminate);
  // Our Windows build of FFmpeg has no assembler files, and what's left of its fast code for resizing pictures
  // draws white or rubbish. Without it they're right, and even quicker.
  av_force_cpu_flags(0);
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  bool selftest = false, clips_only = false, tray = false, after_setup = false;
  for (int i = 1; i < argc; ++i) {
    std::wstring a = argv[i];
    if (a == L"--version" || a == L"-v") {
      attach_console();
      std::printf("Lobby Tapes %s\n", version_full().c_str());
      return 0;
    }
    if (a == L"--quit") {
      return quit_running(L"LobbyTapesMain") ? 0 : 1;  // used by the installer and uninstaller
    }
    if (a == L"--selftest") selftest = true;
    if (a == L"--selftest-clips") selftest = clips_only = true;
    if (a == L"--tray") tray = true;
    if (a == L"--after-setup") after_setup = true;
    if (a == L"--screenshots" && i + 1 < argc) {
      attach_console();
      SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
      CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      Log::init(paths::logs(), "screenshots");
      int rc = run_screenshots(inst, argv[i + 1]);
      std::printf("screenshots %s\n", rc == 0 ? "saved" : "FAILED");
      Log::shutdown();
      return rc;
    }
    if (a == L"--setup-clicks" && i + 1 < argc) {
      attach_console();
      SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
      CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      Log::init(paths::logs(), "setup-clicks");
      const int rc = run_setup_clicks(inst, argv[i + 1]);
      Log::shutdown();
      return rc;
    }
    if (a == L"--setup-shots" && i + 2 < argc) {
      attach_console();
      SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
      CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      Log::init(paths::logs(), "setup-shots");
      int rc = run_setup_shots(inst, argv[i + 1], argv[i + 2]);
      std::printf("first setup %s\n", rc == 0 ? "saved" : "FAILED");
      Log::shutdown();
      return rc;
    }
    if (a == L"--benchmark") {
      attach_console();
      SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
      CoInitializeEx(nullptr, COINIT_MULTITHREADED);
      Log::init(paths::logs(), "benchmark-run");
      int rc = run_benchmark_cli();
      Log::shutdown();
      return rc;
    }
    const bool with_file = a == L"--server-test-file" && i + 2 < argc;
    if (with_file || (a == L"--server-test" && i + 1 < argc)) {
      attach_console();
      CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
      Log::init(paths::logs(), "server-test");
      int rc = with_file ? run_setup_file_test(argv[i + 1], narrow(argv[i + 2])) : run_server_test(narrow(argv[i + 1]));
      std::printf("server test %s\n", rc == 0 ? "passed" : "FAILED");
      Log::shutdown();
      return rc;
    }
  }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  // A copy from before the new name (up to build 104) would record everything a second time, and it
  // keeps its folders busy: it has to be closed before they are taken over.
  if (!selftest) quit_running(L"GameLayersMain");
  Log::init(paths::logs(), selftest ? "selftest-run" : "lobbytapes");
  log_info("Lobby Tapes {} starting", version_full());

  if (selftest) {
    attach_console();
    int rc = run_selftest(clips_only ? SelftestKind::OnlyClips : SelftestKind::Everything);
    std::printf("self-test %s\n", rc == 0 ? "passed" : "FAILED");
    Log::shutdown();
    return rc;
  }

  // One copy at a time: a second launch just opens the Library of the first.
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\LobbyTapesClient");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    // Started in the tray (with Windows, or by a setup that couldn't replace the open copy): that one stays as it is.
    if (HWND w = FindWindowW(L"LobbyTapesMain", nullptr)) PostMessageW(w, WM_SHOW_LIBRARY, tray, 0);
    return 0;
  }
  if (!after_setup && guarded("installing an update", [&] { return install_waiting_update(tray); }, false)) {
    Log::shutdown();
    return 0;
  }
  static App app;  // static: worker threads may outlive run() briefly
  int rc = app.run(inst, tray, after_setup);
  log_info("Lobby Tapes exiting");
  Log::shutdown();
  if (mutex) CloseHandle(mutex);
  return rc;
}
