#include "ui/library.h"
#include "ui/ambience.h"
#include "ui/backdrop.h"
#include "ui/library_parts.h"
#include "ui/mark.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include "gl/background.h"
#include "gl/games.h"
#include "gl/lan.h"
#include "gl/match.h"
#include "gl/packs.h"
#include "gl/log.h"
#include "gl/util.h"
#include "../guard.h"
#include "../muxer.h"
#include <thread>

namespace gl::ui {

using nlohmann::json;

std::wstring kda_text(const json& st) {
  return std::format(L"{} / {} / {}", ji(st, "kills"), ji(st, "deaths"), ji(st, "assists"));
}

std::wstring headline(const json& st) {
  if (auto c = js(st, "champion"); !c.empty()) return w(c);
  return w(js(st, "map_name"));
}

fs::path thumb_of(const std::wstring& folder, const Session& s) {
  auto t = js(s.extra, "thumb");
  return t.empty() ? fs::path() : fs::path(folder) / widen(t);
}

bool is_kill(const std::string& l, const std::string& kind) {
  if (!kind.empty()) return kind == "kill" || kind == "goal";
  return l.find("kill") != std::string::npos || l == "Kill" || l == "Pentakill" || l == "First blood" || l == "Ace" || l == "Headshot" || l == "3K" || l == "4K" ||
         l == "MVP";
}

namespace {

constexpr UINT WM_CLIP_DONE = WM_APP + 50;  // wParam ok, lParam std::wstring* message
constexpr UINT WM_LEVELS_DONE = WM_APP + 54;  // track levels measured for an older recording


using nlohmann::json;

uint64_t folder_bytes(const fs::path& p) {
  uint64_t n = 0;
  std::error_code ec;
  for (auto& e : fs::recursive_directory_iterator(p, ec))
    if (e.is_regular_file(ec)) n += e.file_size(ec);
  return n;
}

}  // namespace

// Folder ids start with the local start time: 2026-12-20_2114
std::wstring when(const Session& s, bool with_time) {
  if (s.id.size() < 15) return w(s.started_utc);
  int y = std::atoi(s.id.substr(0, 4).c_str()), m = std::atoi(s.id.substr(5, 2).c_str()),
      d = std::atoi(s.id.substr(8, 2).c_str());
  const std::wstring hm = w(s.id.substr(11, 2) + ":" + s.id.substr(13, 2));
  SYSTEMTIME now;
  GetLocalTime(&now);
  auto days = [](int y, int m, int d) {  // days since a fixed point, for "yesterday"
    if (m < 3) { y--; m += 12; }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d;
  };
  const int diff = days(now.wYear, now.wMonth, now.wDay) - days(y, m, d);
  static const wchar_t* mon[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
                                 L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
  static const wchar_t* wd[] = {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
  std::wstring day;
  if (diff == 0) day = L"Today";
  else if (diff == 1) day = L"Yesterday";
  else if (diff > 1 && diff < 7) day = wd[(days(y, m, d) + 2) % 7];  // 0 = Sunday for this epoch
  else day = std::format(L"{} {}", d, mon[std::clamp(m, 1, 12) - 1]) + (y != now.wYear ? std::format(L" {}", y) : L"");
  return with_time ? day + L", " + hm : day;
}

namespace {

std::wstring hours(int64_t ms) {
  const int64_t min = ms / 60000;
  if (min < 60) return std::format(L"{}m", min);
  return std::format(L"{}h {}m", min / 60, min % 60);
}

// "45 Rush B meetings": every game has its own words, another one each day.
std::wstring recordings_line(const std::string& id, const std::wstring& name, int n) {
  SYSTEMTIME now;
  GetLocalTime(&now);
  const auto day = std::chrono::sys_days(std::chrono::year(now.wYear) / now.wMonth / now.wDay).time_since_epoch().count();
  const auto* pack = packs::find(id);
  return w(games::recordings_text(pack ? pack->name : narrow(name), n, day));
}

std::wstring gb(uint64_t b) { return w(format_bytes(b)); }

}  // namespace

// Marker colours on the timeline and in the list.
UINT32 marker_color(const Marker& m) {
  if (m.source == MarkerSource::Manual) return kPink;
  const std::string& l = m.label;
  // A game pack says what kind it is.
  if (const std::string kind = m.detail.is_object() ? js(m.detail, "kind") : ""; !kind.empty()) {
    const bool good = m.weight == "high";
    if (is_kill(l, kind)) return kCyan;
    if (kind == "death" || kind == "loss" || (kind == "end" && !good)) return kRed;
    if (kind == "win" || kind == "end") return kGreen;
    if (kind == "assist") return kBlue;
    if (kind == "start" || kind == "area" || kind == "round" || kind == "pit" || kind == "flag" || kind == "death_other" || kind == "goal_other") return kMuted;
    return kGold;
  }
  if (l == "Death" || l == "Defeat") return kRed;
  if (l == "Victory") return kGreen;
  if (l == "Assist") return kBlue;
  if (l == "Round won") return kGreen;
  if (l == "Round lost") return kMuted;
  if (is_kill(l)) return kCyan;
  return kGold;  // objectives
}

// Worth showing on a card.
bool shows_kda(const json& st) { return !headline(st).empty() && st.contains("kills"); }

namespace {

std::wstring result_text(const json& st) {
  auto r = js(st, "result");
  return r == "Win" ? L"WIN" : r == "Lose" ? L"LOSS" : r == "Tie" ? L"DRAW" : L"";
}

fs::path video_of(const std::wstring& folder, const Session& s) {
  for (const auto& f : s.files) {
    auto p = fs::path(folder) / widen(f.name);
    std::error_code ec;
    if (fs::exists(p, ec)) return p;
  }
  return {};
}

}  // namespace

// ---------------------------------------------------------------- window

void LibraryWindow::create(HINSTANCE inst, const std::wstring& root, const std::wstring& build) {
  inst_ = inst;
  root_ = root;
  build_ = build;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesLibrary";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = nullptr;
  wc.hIcon = make_app_icon(32);
  wc.hIconSm = make_app_icon(16);
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(0, L"LobbyTapesLibrary", (L"Lobby Tapes \u2014 " + build).c_str(),
                          WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, nullptr,
                          nullptr, inst, this);
  GetWindowRect(hwnd_, &born_);
  frames_.tell(hwnd_, WM_FRAME_READY);
  waves_.tell(hwnd_, WM_FRAME_READY);
}

void LibraryWindow::show() {
  if (!hwnd_) return;
  refresh();
  RECT now{};
  if (GetWindowRect(hwnd_, &now) && EqualRect(&now, &born_)) put_in_middle(hwnd_, 1280, 800);  // the first time; after that it stays where you leave it
  born_ = {};
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
  SetForegroundWindow(hwnd_);
  if (hub_) hub_->refresh();
  SetTimer(hwnd_, TIMER_CREW_POLL, 60'000, nullptr);
  SetTimer(hwnd_, TIMER_SOUND, 150, nullptr);  // a video that starts, by itself or not, makes the rest quiet
}

void LibraryWindow::set_recordings_dir(const std::wstring& dir) {
  if (dir == root_) return;
  root_ = dir;
  go(Page::Home);
  refresh();
}

void LibraryWindow::stop_playback() {
  if (player_.is_open()) player_.pause();
  for (auto& c : cams_) if (c.p) c.p->pause();
}

float LibraryWindow::dip(int px) const { return px * 96.f / (float)GetDpiForWindow(hwnd_); }

LRESULT CALLBACK LibraryWindow::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<LibraryWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<LibraryWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("library window", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT LibraryWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
  // You don't have to wait for the way to end: a click or a key and you're there, and it counts.
  if (on_the_way_) {
    const bool press = m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN;
    if (press && GetTickCount64() - left_at_ < GetDoubleClickTime()) return 0;  // the second half of a double click
    if (press || m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_MOUSEWHEEL || m == WM_XBUTTONUP || m == WM_SIZE || m == WM_CLOSE) {
      arrive();
      if (const HWND c = child(); c && (press || m == WM_KEYDOWN || m == WM_MOUSEWHEEL)) {
        POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (m == WM_KEYDOWN || m == WM_MOUSEWHEEL) return SendMessageW(c, m, wp, lp);
        if (MapWindowPoints(hwnd_, c, &at, 1); at.y >= 0) return SendMessageW(c, m, wp, MAKELPARAM(at.x, at.y));
      }
    }
  }
  switch (m) {
    case WM_CREATE: {
      BOOL dark = TRUE;
      DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
      wear_caption();
      return 0;
    }
    case WM_ACTIVATE:
      active_ = LOWORD(wp) != WA_INACTIVE;
      picture_rest();
      break;
    case WM_SIZE:
      cv_.resize(LOWORD(lp), HIWORD(lp));
      if (wp != SIZE_MINIMIZED) backdrop().shape(LOWORD(lp), HIWORD(lp));
      if (page_ == Page::Settings || page_ == Page::Crew || page_ == Page::Packs) place_child();
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_DPICHANGED: {
      auto* r = reinterpret_cast<RECT*>(lp);
      SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
      return 0;
    }
    case WM_GETMINMAXINFO: {
      auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
      mm->ptMinTrackSize = {900, 620};
      return 0;
    }
    case WM_PAINT: {
      if (cv_.painted_picture()) return 0;
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE:
      multicam_ = false;
      cams_.clear();
      player_.close();
      ShowWindow(hwnd_, SW_HIDE);  // stays in the tray
      KillTimer(hwnd_, TIMER_SOUND);
      go(Page::Home);
      return 0;
    case WM_TIMER:
      if (wp == TIMER_SOUND) return sound_rest(), 0;
      if (wp == TIMER_TOAST) {
        KillTimer(hwnd_, TIMER_TOAST);
        toast_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      if (wp == TIMER_CREW_POLL && hub_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
        hub_->refresh();
        ask_who_played(false);
      }
      if (wp == TIMER_CREW_ANIM) {
        if (!hub_ || !hub_->transfers().active()) KillTimer(hwnd_, TIMER_CREW_ANIM);
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      if (wp == TIMER_BAR) bar_tick();
      if (wp == TIMER_CREW_ANIM + 100) InvalidateRect(hwnd_, nullptr, FALSE);  // the blinking line in the clip's name
      if (wp == TIMER_PLAYHEAD) {
        player_.tick();
        follow();
        clip_tick();
        ask_who_played(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    case WM_LBUTTONDOWN: press(hwnd_, cv_, dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))); return 0;
    case WM_FRAME_READY: InvalidateRect(hwnd_, nullptr, FALSE); return 0;
    case WM_CLIP_SAVED: {
      std::unique_ptr<ClipDone> d(reinterpret_cast<ClipDone*>(lp));
      if (d->waited.empty()) saved_clip(*d);
      else waited_clip(*d);
      return 0;
    }
    case WM_CHAR:
      if (save_.open && save_.typing && save_.step == 0) {
        bool changed = false;
        save_.name.character((wchar_t)wp, &changed);
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    case WM_LEVELS_DONE: refresh(); return 0;
    case WM_CLIP_DONE: {
      std::unique_ptr<std::wstring> msg(reinterpret_cast<std::wstring*>(lp));
      --exporting_;
      toast(msg ? *msg : std::wstring(wp ? L"Clip saved" : L"Clip failed"));
      refresh();
      return 0;
    }
    case WM_MOUSEMOVE: moved(hwnd_, cv_, dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))); return 0;
    case WM_MOUSELEAVE:
      tracking_ = false;
      mouse_x_ = mouse_y_ = -1;
      hover_id_ = hover_arg_ = 0;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(full_ && bar_a_ <= 0 && !save_.open ? nullptr : cursor_for(hover_id_));
        return TRUE;
      }
      break;
    case WM_LBUTTONUP: release(cv_, dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))); return 0;
    case WM_LBUTTONDBLCLK: return 0;
    case WM_XBUTTONUP:
      if (save_.open) close_save();
      else if (full_) go_full(false);
      else if (clip_.on) stop_clip_mode();
      else if (page_ == Page::Look) take_look();
      else if (page_ != Page::Home) go(page_ == Page::Match ? Page::Game : Page::Home);
      return TRUE;
    case WM_MOUSEWHEEL: scroll(-GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 90.f); return 0;
    case WM_KEYDOWN:
      if (full_) wake();
      if (save_key(wp) || clip_key(wp) || look_key(wp)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      if (page_ == Page::Settings && wp == VK_ESCAPE) close_settings_page();
      else if ((wp == VK_ESCAPE || wp == VK_BACK) && page_ != Page::Home) go(page_ == Page::Match ? Page::Game : Page::Home);
      else if (wp == VK_SPACE && page_ == Page::Match) {
        if (!player_.is_open()) play_from(0);
        else player_.toggle();
      } else if (wp == VK_F5) refresh();
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

// ---------------------------------------------------------------- data

void LibraryWindow::refresh() {
  entries_.clear();
  groups_.clear();
  total_bytes_ = 0;
  for (auto& dir : match_dirs({fs::path(root_), fs::path(archive_)})) {
    auto s = load_session(dir / L"session.json");
    if (!s) continue;
    Entry en{dir.wstring(), *s, folder_bytes(dir), json::object()};
    if (s->extra.contains("stats") && s->extra["stats"].is_object()) en.stats = s->extra["stats"];
    total_bytes_ += en.bytes;
    entries_.push_back(std::move(en));
  }
  std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.s.id > b.s.id; });
  for (int i = 0; i < (int)entries_.size(); ++i) {
    const auto& s = entries_[i].s;
    auto it = std::find_if(groups_.begin(), groups_.end(), [&](const Group& g) { return g.id == s.game_id; });
    if (it == groups_.end()) {
      groups_.push_back({s.game_id, w(s.game_name.empty() ? s.game_id : s.game_name), {}, 0});
      it = groups_.end() - 1;
    }
    it->idx.push_back(i);
    it->total_ms += s.duration_ms();
  }
  if (page_ == Page::Match && !match()) go(group() ? Page::Game : Page::Home);
  else if (page_ == Page::Game && !group()) go(Page::Home);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

const LibraryWindow::Group* LibraryWindow::group() const {
  for (auto& g : groups_)
    if (g.id == game_id_) return &g;
  return nullptr;
}

int LibraryWindow::match_index() const {
  for (int i = 0; i < (int)entries_.size(); ++i)
    if (entries_[i].s.id == match_id_) return i;
  return -1;
}

const LibraryWindow::Entry* LibraryWindow::match() const {
  int i = match_index();
  return i >= 0 ? &entries_[i] : nullptr;
}

void LibraryWindow::open_match(const std::string& id) {
  refresh();
  match_id_ = id;
  if (auto* e = match()) {
    game_id_ = e->s.game_id;
    go(Page::Match);
  }
}

void LibraryWindow::show_game(const std::string& id) {
  refresh();
  game_id_ = id;
  go(group() ? Page::Game : Page::Home);
}

void LibraryWindow::show_settings_page() {
  if (page_ != Page::Settings) before_settings_ = page_;
  go(Page::Settings);
}

void LibraryWindow::close_settings_page() {
  if (page_ == Page::Settings) go(before_settings_ == Page::Settings ? Page::Home : before_settings_);
}

void LibraryWindow::place_child() {
  const HWND crew = crew_view_ ? crew_view_->hwnd() : nullptr;
  const HWND packs = packs_view_ ? packs_view_->hwnd() : nullptr;
  const HWND on = child();
  for (HWND h : {settings_view_, crew, packs}) if (h && h != on) ShowWindow(h, SW_HIDE);
  if (on) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int top = (int)std::lround(kHead * GetDpiForWindow(hwnd_) / 96.f);
    const bool shown = IsWindowVisible(on);
    SetWindowPos(on, HWND_TOP, 0, top, rc.right, std::max<int>(0, rc.bottom - top), (on_the_way_ ? 0 : SWP_SHOWWINDOW) | SWP_NOACTIVATE);  // on the way it's part of the picture
    if (!shown && !on_the_way_) SetFocus(on);  // not on every resize: you may be typing
  }
  if (crew_view_) crew_view_->visible(on && on == crew);
  if (packs_view_) packs_view_->visible(on && on == packs);
}

void LibraryWindow::go(Page p) {
  arrive();
  const Page from = page_;
  const themes::Move* const way = way_to(p);
  if (way) {
    if (const HWND c = child(); c && IsWindowVisible(c)) draw_child(cv_.sheet(), false);
    on_the_way_ = cv_.hold();
  }
  close_save();
  stop_clip_mode();
  go_full(false);
  drag_ = D_NONE;
  scrub_ = scrub_sent_ = -1;
  if (p != Page::Match) {
    frames_.let_go();
    waves_.let_go();
    player_.close();
    KillTimer(hwnd_, TIMER_PLAYHEAD);
  }
  multicam_ = false;
  cams_.clear();
  angle_id_.clear();
  audio_ = 0;
  page_ = p;
  tab_ = 0;
  scroll_ = 0;
  marker_scroll_ = 0;
  crew_scroll_ = 0;
  hover_id_ = 0;
  place_child();
  picture_rest();
  ask_who_played(false);
  InvalidateRect(hwnd_, nullptr, FALSE);
  if (on_the_way_) set_out(*way, from);
}

void LibraryWindow::scroll(float dy) {
  if (page_ == Page::Match && inside(crew_box_, mouse_x_, mouse_y_)) {
    const float view = crew_box_.bottom - crew_box_.top;
    crew_scroll_ = std::clamp(crew_scroll_ + dy, 0.f, std::max(0.f, crew_content_h_ - view));
  } else if (page_ == Page::Match) {
    if (inside(markers_box_, mouse_x_, mouse_y_)) {
      const float max = std::max(0.f, marker_content_h_ - (markers_box_.bottom - markers_box_.top));
      marker_scroll_ = std::clamp(marker_scroll_ + dy, 0.f, max);
    }
  } else {
    scroll_ = std::clamp(scroll_ + dy, 0.f, std::max(0.f, content_h_ - view_h_));
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::set_status(const LibraryStatus& s) {
  if (s.recording == status_.recording && s.server == status_.server && s.server_mismatch == status_.server_mismatch &&
      s.update_ready == status_.update_ready)
    return;
  status_ = s;
  if (hwnd_ && IsWindowVisible(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------- actions

void LibraryWindow::click(Canvas& c, float x, float y) {
  const auto* found = c.hit_at(x, y);
  if (!found) return;
  if (found->id != H_TIMELINE && found->id != H_STRIP) ambience().tap();
  const Canvas::Hit at = *found;  // drawing makes a new list
  const auto* h = &at;
  if (save_click(h->id, h->arg) || clip_click(h->id, h->arg) || look_click(h->id, h->arg)) return InvalidateRect(hwnd_, nullptr, FALSE), void();
  switch (h->id) {
    case H_BACK: go(page_ == Page::Match ? Page::Game : Page::Home); break;
    case H_GAME:
      if (h->arg >= 0 && h->arg < (int)groups_.size()) {
        game_id_ = groups_[h->arg].id;
        go(Page::Game);
      }
      break;
    case H_MATCH:
      if (h->arg >= 0 && h->arg < (int)entries_.size()) {
        match_id_ = entries_[h->arg].s.id;
        go(Page::Match);
      }
      break;
    case H_SETTINGS:
      if (page_ == Page::Settings) close_settings_page();
      else if (on_settings) on_settings();
      break;
    case H_PACKS:
      if (page_ == Page::Packs) go(Page::Home);
      else show_packs();
      break;
    case H_OFFER_YES:
    case H_OFFER_NO: {
      const std::string id = std::exchange(offer_.id, {});
      if (on_offer && !id.empty()) on_offer(id, h->id == H_OFFER_YES);
      break;
    }
    case H_CREW: go(page_ == Page::Crew ? Page::Home : Page::Crew); break;
    case H_ANGLE: {
      const int64_t at = player_.is_open() ? pos_ms() : 0;
      auto list = angles();
      if (h->arg == 0) {
        angle_id_.clear();
        play_from(at);
      } else if (h->arg - 1 < (int)list.size()) {
        const auto& a = list[h->arg - 1];
        angle_id_ = crew().videos[a.video].id;
        if (a.cached) play_from(at);
        else download_video(a.video, true, at);
      }
      break;
    }
    case H_MULTICAM: multicam_ ? stop_multicam() : start_multicam(); break;
    case H_GRID: grid_ = !grid_; break;
    case H_VIEW: if (h->arg >= 0 && h->arg < (int)shown_.size()) show_big(std::string(shown_[(size_t)h->arg])); break;
    case H_MATE_WATCH: watch_mate(h->arg, player_.is_open() ? pos_ms() : 0); break;
    case H_MATE_FULL: full_quality_menu(h->arg); break;
    case H_MATE_KILL:
      // A few seconds before it, from the eyes of whoever made it.
      if (h->arg >= 0 && h->arg < (int)kills_.size()) watch_mate(kills_[(size_t)h->arg].mate, std::max<int64_t>(0, kills_[(size_t)h->arg].t - 5000));
      break;
    case H_CLIP_SHARE: share_clip(h->arg); break;
    case H_AUDIO: choose_audio(audio_btn_); break;
    case H_UPDATE: if (on_update) on_update(); break;
    case H_ROOT: ShellExecuteW(hwnd_, L"open", root_.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case H_REFRESH: refresh(); break;
    case H_PLAY:
      if (!player_.is_open()) play_from(0);
      else player_.toggle();
      break;
    case H_TIMELINE: {
      if (hover_kill_ >= 0 && hover_kill_ < (int)kills_.size()) {  // a friend's kill: from their eyes
        const auto k = kills_[(size_t)hover_kill_];
        watch_mate(k.mate, std::max<int64_t>(0, k.t - 5000));
        break;
      }
      if (clip_.on || full_) go_to(time_at(x));
      else play_from(time_at(x));
      break;
    }
    case H_FRAME:
    case H_MARKER: play_from(h->arg); break;
    case H_FOLDER:
      if (auto* e = match()) ShellExecuteW(hwnd_, L"open", e->folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      break;
    case H_EXTERNAL:
      if (auto* e = match()) {
        auto v = video_of(e->folder, e->s);
        player_.pause();
        if (!v.empty()) ShellExecuteW(hwnd_, L"open", v.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      }
      break;
    case H_DELETE: delete_match(); break;
    case H_CLIP_MODE: start_clip_mode(); break;
    case H_KEEP:
      if (auto* e = match()) {
        bool kept = false;
        if (edit_session(fs::path(e->folder) / L"session.json", [&](Session& s) { kept = s.kept = !s.kept; })) {
          toast(kept ? L"Kept: this recording is never removed or compressed automatically"
                     : L"No longer kept: the storage cap and compression can include it");
          refresh();
        }
      }
      break;
    case H_TAB: tab_ = h->arg; marker_scroll_ = 0; break;
    case H_HL_SAVE:
      if (auto* e = match(); e && h->arg >= 0 && h->arg < (int)e->s.highlights.size()) {
        const auto& hl = e->s.highlights[h->arg];
        export_clip(hl.start_ms, hl.end_ms, hl.label, h->arg);
      }
      break;
    case H_WAIT_NOW:
      if (auto* e = match(); e && h->arg < (int)waiting_in(e->s).size()) make_waiting(js(waiting_in(e->s)[(size_t)h->arg], "id"));
      break;
    case H_WAIT_DROP: drop_waiting(h->arg); break;
    case H_CLIP_PLAY:
    case H_CLIP_SHOW:
      if (auto* e = match(); e && e->s.extra.contains("clips") && e->s.extra["clips"].is_array() &&
                             h->arg >= 0 && h->arg < (int)e->s.extra["clips"].size()) {
        const fs::path f = fs::path(e->folder) / widen(js(e->s.extra["clips"][h->arg], "file"));
        player_.pause();
        if (h->id == H_CLIP_PLAY) ShellExecuteW(hwnd_, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        else {
          std::wstring args = L"/select,\"" + f.wstring() + L"\"";
          ShellExecuteW(hwnd_, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        }
      }
      break;
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

int64_t LibraryWindow::pos_ms() const {
  if (scrub_ >= 0) return scrub_;  // being dragged there
  const Entry* e = match();
  if (!e || !player_.is_open()) return 0;
  int64_t pos = player_.position_ms();
  for (auto& a : angles())
    if (player_.file() == crew_cache_file(crew().videos[a.video].id)) return pos + a.offset_ms;
  for (auto& f : e->s.files)
    if (player_.file().filename() == fs::path(widen(f.name)).filename()) return pos + f.start_ms;
  return pos;
}

bool LibraryWindow::open_at(int64_t* t, bool quietly) {
  const Entry* e = match();
  if (!e || demo_here_) return false;
  const int64_t ms = std::max<int64_t>(0, *t);
  if (crew_clip()) {
    clip_.shown = clip_.edit.part_at(ms);
    if (const auto id = view_in_clip(clip_.shown, ms); owner_of(id) != owner_of(angle_id_) && !trade(id)) angle_id_ = id;
  }
  Source src = source_of(angle_id_, ms);
  if (src.file.empty() && !angle_id_.empty()) {
    angle_id_.clear();  // not here (yet): back to your own view
    src = source_of("", ms);
  }
  if (src.file.empty()) return false;
  const int want_audio = angle_id_.empty() ? audio_ : 0;  // a friend's copy has one track
  if (!player_.is_open() || player_.file() != src.file || player_.audio_track() != want_audio) {
    if (!player_.open(hwnd_, src.file, want_audio)) {
      if (!quietly && !trying_)
        MessageBoxW(hwnd_, L"Windows couldn't open this video. Try \"Open in your player\".", L"Lobby Tapes", MB_ICONWARNING);
      return false;
    }
    player_.no_cursor = [this] { return full_ && bar_a_ <= 0; };
    set_pace();
  }
  place_player();
  *t = std::max<int64_t>(0, ms - src.start_ms);
  return true;
}

void LibraryWindow::play_from(int64_t ms) {
  if (!open_at(&ms)) return;
  player_.seek(ms);
  player_.play();
  for (auto& c : cams_) c.jump = true;
}

void LibraryWindow::place_player() {
  if (!player_.is_open()) return;
  if (on_the_way_) return player_.place({});  // the page isn't there yet
  if (save_.open) return player_.place({});  // it's a window of its own, and would lie over the save window
  const float s = GetDpiForWindow(hwnd_) / 96.f;
  RECT r{(LONG)std::lround(video_.left * s), (LONG)std::lround(video_.top * s), (LONG)std::lround(video_.right * s),
         (LONG)std::lround(video_.bottom * s)};
  player_.place(r);
}

void LibraryWindow::delete_match() {
  const Entry* e = match();
  if (!e) return;
  auto msg = std::format(L"Delete this {} recording from {}?\n\nIt goes to the Recycle Bin ({}), so you can still get it back.",
                         w(e->s.game_name), when(e->s), gb(e->bytes));
  if (MessageBoxW(hwnd_, msg.c_str(), L"Lobby Tapes", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
  stop_multicam();  // your own video may be one of the small ones
  stop_clip_mode();
  frames_.let_go();
  waves_.let_go();
  player_.close();
  std::wstring from = e->folder;
  from.push_back(L'\0');  // double-null terminated
  SHFILEOPSTRUCTW op{};
  op.hwnd = hwnd_;
  op.wFunc = FO_DELETE;
  op.pFrom = from.c_str();
  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
  if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) {
    MessageBoxW(hwnd_, L"Couldn't move it to the Recycle Bin. Is the video open in another program?", L"Lobby Tapes",
                MB_ICONWARNING);
    return;
  }
  log_info("library: deleted {} (to the Recycle Bin)", e->s.id);
  go(Page::Game);
  refresh();
}

int64_t LibraryWindow::time_at(float x) const {
  const float f = std::clamp((x - timeline_.left) / std::max(1.f, timeline_.right - timeline_.left), 0.f, 1.f);
  return (int64_t)(f * timeline_ms_);
}

void LibraryWindow::toast(const std::wstring& t) {
  toast_ = t;
  SetTimer(hwnd_, TIMER_TOAST, 4000, nullptr);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::measure_tracks() {
  const Entry* e = match();
  if (!e || measured_ == e->s.id) return;
  // Older recordings: measure the tracks once, in the background, so silent ones are marked.
  if (!e->s.extra.contains("track_levels") && e->s.state != SessionState::Recording && !e->s.files.empty()) {
    const fs::path folder = e->folder, file = folder / widen(e->s.files.front().name);
    HWND hw = hwnd_;
    background([=] {
      guarded("track levels", [&] {
        auto lv = audio_levels_db(file);
        if (lv.empty()) return;
        edit_session(folder / L"session.json", [&](Session& s) {
          s.extra["track_levels"] = lv;
          std::string line;
          for (size_t i = 0; i < lv.size(); ++i)
            line += std::format("{}{} {:.0f} dB", i ? ", " : "", i < s.tracks.size() ? s.tracks[i].name : "?", lv[i]);
          log_info("track levels of {}: {}", s.id, line);
        });
        PostMessageW(hw, WM_LEVELS_DONE, 0, 0);
      });
    });
  }
  // Work out, in the background, which track Windows' player calls which (it lists them
  // in its own order), so the first press of play is quick and plays the right sound.
  if (e->s.state != SessionState::Recording) {
    std::vector<fs::path> files;
    for (auto& f : e->s.files) files.push_back(fs::path(e->folder) / widen(f.name));
    background([files] {
      guarded("audio order", [&] {
        for (auto& f : files) if (fs::exists(f)) audio_streams_by_sound(f);
        return true;
      });
    });
  }
  measured_ = e->s.id;
}

void LibraryWindow::choose_audio(D2D1_RECT_F at) {
  const Entry* e = match();
  if (!e || e->s.tracks.empty()) return;
  HMENU menu = CreatePopupMenu();
  const json lv = e->s.extra.contains("track_levels") && e->s.extra["track_levels"].is_array() ? e->s.extra["track_levels"] : json::array();
  for (size_t i = 0; i < e->s.tracks.size(); ++i) {
    std::wstring t = w(e->s.tracks[i].name);
    if (i < lv.size() && lv[i].is_number()) t += lv[i].get<double>() < -60 ? L"\t(silent)" : L"";
    AppendMenuW(menu, MF_STRING | ((int)i == audio_ ? MF_CHECKED : 0), i + 1, t.c_str());
  }
  const float s = GetDpiForWindow(hwnd_) / 96.f;
  POINT p{(LONG)(at.left * s), (LONG)(at.bottom * s)};
  ClientToScreen(hwnd_, &p);
  const int r = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, hwnd_, nullptr);
  DestroyMenu(menu);
  if (r <= 0 || r - 1 == audio_) return;
  audio_ = r - 1;
  if (player_.is_open() && angle_id_.empty()) {
    const int64_t at_ms = pos_ms();
    const bool was = player_.playing();
    play_from(at_ms);  // reopens with the other track, same moment
    if (!was) player_.pause();
  }
  toast(L"Listening to: " + w(e->s.tracks[audio_].name));
}

// One press on a highlight: that moment, cut out of the recording as it is, with the normal sound.
// Cut on a worker thread; the session file is updated there and the page
// refreshed when it's done.
void LibraryWindow::export_clip(int64_t start_ms, int64_t end_ms, const std::string& label, int highlight) {
  const Entry* e = match();
  if (!e) return;
  const MediaFile* part = nullptr;
  for (auto& f : e->s.files)
    if (start_ms >= f.start_ms || !part) part = &f;
  if (!part) return;
  const fs::path folder = e->folder, src = folder / widen(part->name);
  const int64_t off = part->start_ms;
  const fs::path dir = clips_folder();
  const std::string title = label.empty() ? "Clip" : label;
  const std::wstring stem = widen(file_name_for(title + ", " + format_duration(start_ms)));
  std::error_code there;
  fs::path dst = dir / (stem + L".mp4");
  for (int i = 2; fs::exists(dst, there); ++i) dst = dir / std::format(L"{} ({}).mp4", stem, i);
  AudioPlan plan;
  std::string audio_note;
  const ClipMix normal;
  for (auto& t : clip_tracks(e->s)) {
    if (normal.loud(t.kind) <= 0) continue;
    plan.mix.push_back(t.track);
    if (mic_mono_ && t.kind == ClipSound::Mic) plan.mono.push_back(t.track);
    audio_note += (audio_note.empty() ? "" : " + ") + std::string(sound_name(t.kind));
  }
  if (plan.mix.size() == 1 && plan.mono.empty()) std::swap(plan.copy, plan.mix);  // one track as it is
  ++exporting_;
  toast(L"Saving clip\u2026");
  HWND hw = hwnd_;
  background([=] {
    std::string err;
    bool ok = guarded("clip", [&] {
      std::error_code ec;
      fs::create_directories(dir, ec);
      if (!cut_with_audio(src, dst, start_ms - off, end_ms - off, plan, &err)) return false;
      const std::string name = narrow(dst.wstring());
      return edit_session(folder / L"session.json", [&](Session& s) {
        if (!s.extra.contains("clips") || !s.extra["clips"].is_array()) s.extra["clips"] = nlohmann::json::array();
        auto& list = s.extra["clips"];
        list.push_back({{"file", name}, {"start_ms", start_ms}, {"end_ms", end_ms}, {"label", title}, {"audio", audio_note}});
        if (highlight >= 0 && highlight < (int)s.highlights.size()) s.highlights[highlight].file = name;
      });
    }, false);
    auto* msg = new std::wstring(ok ? L"Clip saved: " + dst.filename().wstring()
                                    : L"Couldn't save the clip" + (err.empty() ? L"" : L": " + widen(err)));
    if (ok) log_info("clip saved {}", narrow(dst.filename().wstring()));
    else log_warn("clip failed: {}", err);
    if (!PostMessageW(hw, WM_CLIP_DONE, ok, reinterpret_cast<LPARAM>(msg))) delete msg;
  });
}

// ---------------------------------------------------------------- crew

const CrewData& LibraryWindow::crew() const {
  static const CrewData none;
  return hub_ ? hub_->data() : none;
}

void LibraryWindow::set_crew(CrewHub* hub, CrewView* view) {
  hub_ = hub;
  crew_view_ = view;
  hub_->on_data([this] {
    make_waiting();
    if (IsWindowVisible(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
  });
  crew_view_->on_watch = [this](const CrewVideo& v) { watch(v); };
  crew_view_->was_there = [this](const CrewVideo& v) {
    return std::any_of(entries_.begin(), entries_.end(), [&](auto& e) { return same_match(js(e.s.extra, "match_key"), v.match_key); });
  };
}

bool LibraryWindow::busy() const {
  if (!IsWindowVisible(hwnd_)) return false;
  return clip_.on || save_.open || full_ || exporting_ > 0 || (player_.is_open() && player_.playing());
}

void LibraryWindow::show_crew(CrewView::Page p) {
  show();
  if (crew_view_) crew_view_->open(p);
  if (page_ != Page::Crew) go(Page::Crew);
}

// A downloaded video from a friend. In the same match? Then in sync with your own recording.
void LibraryWindow::watch(const CrewVideo& v) {
  if (v.kind != "clip")
    for (auto& en : entries_)
      if (same_match(js(en.s.extra, "match_key"), v.match_key)) {
        match_id_ = en.s.id;
        game_id_ = en.s.game_id;
        go(Page::Match);
        angle_id_ = v.id;
        for (auto& a : angles()) if (crew().videos[a.video].id == v.id) return play_from(a.offset_ms);
        return play_from(0);
      }
  ShellExecuteW(hwnd_, L"open", crew_cache_file(v.id).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

std::wstring LibraryWindow::game_title(const std::string& id) const {
  if (auto* p = packs::find(id)) return w(p->name);
  for (auto& g : groups_)
    if (g.id == id) return g.name;
  return id.empty() ? L"A game" : w(id);
}

namespace {
bool sent_in_lan(const Session& s) { return s.extra.contains("lan") && s.extra["lan"].is_object() && js(s.extra["lan"], "status") == "uploaded"; }
}  // namespace

std::vector<LibraryWindow::Angle> LibraryWindow::angles() const {
  std::vector<Angle> out;
  const Entry* e = match();
  if (!e) return out;
  const std::string key = e->s.extra.value("match_key", "");
  if (key.empty() || !parse_utc_iso(e->s.started_utc)) return out;
  for (int i = 0; i < (int)crew().videos.size(); ++i) {
    const auto& v = crew().videos[i];
    if (v.kind == "clip" || !same_match(key, v.match_key) || v.owner == crew().me) continue;
    Angle a;
    a.video = i;
    a.name = w(v.owner_name) + (v.kind == "full" ? L" \u00b7 full" : v.kind == "game" ? L" \u00b7 full quality" : L"") + (v.lan ? L" \u00b7 LAN" : L"");
    if (!shared_moment_offset(key, v.match_key) && !parse_utc_iso(v.start_utc)) continue;
    a.offset_ms = offset_of(v.owner, v.session_id, v.match_key, v.start_utc) + v.range_start_ms;
    a.cached = here(i);
    out.push_back(a);
  }
  return out;
}

void LibraryWindow::download_video(int i, bool then_play, int64_t at) {
  if (!hub_ || i < 0 || i >= (int)crew().videos.size()) return;
  const CrewVideo v = crew().videos[i];
  SetTimer(hwnd_, TIMER_CREW_ANIM, 400, nullptr);
  toast(L"Getting " + w(v.owner_name) + L"\u2019s view\u2026");
  for (int p : parts_of(i)) {
    if (crew_cached(crew().videos[(size_t)p])) continue;
    hub_->download(CrewVideo(crew().videos[(size_t)p]), [this, then_play, at, id = v.id] {
      if (then_play && page_ == Page::Match && id == angle_id_) {
        bool all = false;
        for (int k = 0; k < (int)crew().videos.size(); ++k) if (crew().videos[(size_t)k].id == id) all = here(k);
        if (all) play_from(at >= 0 ? at : pos_ms());
      }
      InvalidateRect(hwnd_, nullptr, FALSE);
    }, true);
  }
}

// A stretch of a friend's match, in the quality they recorded it.
void LibraryWindow::ask_for(const CrewVideo& v, int64_t from, int64_t to) {
    if (!hub_ || to <= from) return;
    ClipAsk ask;
    ask.owner = v.owner;
    ask.session_id = v.session_id;
    ask.game_id = v.game_id;
    ask.game = v.game;
    ask.match_key = v.match_key;
    ask.start_utc = v.start_utc;
    ask.range_start_ms = from;
    ask.range_end_ms = to;
    const std::wstring who = w(v.owner_name);
    toast(std::format(L"Asking {} for {} \u2013 {} in full quality\u2026", who, w(format_duration(ask.range_start_ms)), w(format_duration(ask.range_end_ms))));
    hub_->run([ask] {
      CrewHub::Answer r;
      r.ok = ask_for_clip(ask, &r.error);
      return r;
    }, [this, who](const CrewHub::Answer& r) {
      toast(r.ok ? L"Asked " + who + L". You\u2019ll hear when it\u2019s here." : L"Couldn\u2019t ask: " + widen(r.error));
      hub_->refresh();
    });
}

std::wstring LibraryWindow::share_state(const json& c) const {
  const Entry* e = match();
  if (!e || !hub_ || !crew().signed_in) return {};
  if (auto t = hub_->transfers().find("clip:" + e->s.id + "/" + narrow(fs::path(widen(js(c, "file"))).filename().wstring()))) {
    if (t->state < Transfer::Done) return L"Sending\u2026";
    if (t->state == Transfer::Done) return L"Shared \u2713";
  }
  for (auto& v : crew().videos)
    if (v.kind == "clip" && v.owner == crew().me && v.session_id == e->s.id && v.range_start_ms == ji(c, "start_ms") && v.range_end_ms == ji(c, "end_ms")) return L"Shared \u2713";
  return {};
}

void LibraryWindow::share_clip(int i) {
  const Entry* e = match();
  if (!e || !hub_ || !e->s.extra.contains("clips") || i < 0 || i >= (int)e->s.extra["clips"].size()) return;
  if (!crew().signed_in) return show_crew();  // join one first
  const auto c = local_clip(e->folder, e->s, e->s.extra["clips"][i]);
  if (!c) return toast(L"That clip isn\u2019t on this PC any more");
  hub_->share(to_outbox(*c));
  SetTimer(hwnd_, TIMER_CREW_ANIM, 400, nullptr);
  toast(L"Sharing it with your crew. You can follow it on the Crew page, under Transfers.");
}

// ---------------------------------------------------------------- painting

void LibraryWindow::paint() {
  if (!cv_.begin(hwnd_)) return;
  cv_.clear(kNight);
  switch (page_) {
    case Page::Home: paint_home(); break;
    case Page::Game: paint_game(); break;
    case Page::Match: paint_match(); break;
    case Page::Crew:
    case Page::Packs:
    case Page::Settings: break;  // these draw themselves below the header
    case Page::Look: paint_look(); break;
  }
  if (!offer_.id.empty() && (page_ == Page::Home || page_ == Page::Game)) paint_offer();
  if (!full_ && page_ != Page::Look) paint_header();  // last: on top of scrolled content
  if (save_.open) paint_save();
  if (!toast_.empty() && (!full_ || save_.open)) {
    const float tw = cv_.text_width(toast_, 14) + 36, W = cv_.width(), H = cv_.height();
    D2D1_RECT_F r{(W - tw) / 2, H - 64, (W + tw) / 2, H - 24};
    cv_.fill(r, kPanel2, 0.97f, 20);
    cv_.stroke(r, kCyan, 0.5f, 20);
    cv_.text(toast_, r, 14, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  if (on_the_way_ && child()) draw_child(cv_.sheet(), true);
  cv_.end();
  if (page_ == Page::Match && !on_the_way_) {
    place_player();
    place_cams();
  }
}

void LibraryWindow::paint_header() {
  const float W = cv_.width();
  cv_.fill({0, 0, W, kHead}, kNight);
  cv_.line({0, kHead - 0.5f}, {W, kHead - 0.5f}, 0xFFFFFF, 0.07f);
  // While it records, the reels go on a step every time the clock beside them does. Nothing is drawn just for that: a game is running.
  const float reels = status_.is_recording ? (float)(GetTickCount64() / 1000 % 12) * 30.f : 0.f;
  draw_mark(cv_.rt(), {kPad - 6, 12, kPad + 46, 64}, 1, reels);
  draw_name(cv_.rt(), kPad + 56, 19, 36);
  cv_.text(build_, {kPad + 56, 40, kPad + 400, 60}, 12.5f, kMuted);

  // Buttons on the right: Settings, Crew, Recordings folder.
  float x = W - kPad;
  auto pill = [&](const std::wstring& t, int id, bool accent = false) {
    const float tw = cv_.text_width(t, 13.5f) + (accent ? 34 : 28);
    D2D1_RECT_F r{x - tw, 22, x, 54};
    const bool hov = hover_id_ == id;
    if (accent) cv_.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.88f, 16);
    else cv_.fill(r, hov ? kPanel2 : kPanel, 1, 16);
    cv_.stroke(r, 0xFFFFFF, hov ? 0.18f : 0.09f, 16);
    cv_.text(t, r, 13.5f, accent ? kNight : kText, 1, accent ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(r, id);
    x -= tw + 10;
  };
  pill(page_ == Page::Settings ? L"\u2715  Close settings" : L"\u2699  Settings", H_SETTINGS);
  {
    int asks = 0;
    for (auto& r : crew().requests) asks += r.needs_me();
    pill(page_ == Page::Crew ? std::wstring(L"\u2715  Close crew") : asks ? std::format(L"Crew  \u2022 {}", asks) : std::wstring(L"Crew"), H_CREW);
  }
  if (packs_view_) pill(page_ == Page::Packs ? L"\u2715  Close packs" : L"Game packs", H_PACKS);
  // The folder is one click away in Settings too: it makes room in a small window.
  if (W > 1080 || !status_.update_ready) pill(L"Recordings folder", H_ROOT);
  if (status_.update_ready) pill(L"Restart to update", H_UPDATE, true);

  // Status in the middle: recording state and Crew Clips server.
  const float sx = kPad + 260, sw = x - sx - 10;
  if (sw > 120) {
    if (status_.is_recording) cv_.circle({sx + sw - cv_.text_width(status_.recording, 13.5f) - 12, 29}, 4.5f, kRed);
    cv_.text(status_.recording, {sx, 18, sx + sw, 40}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    cv_.text(status_.server, {sx, 40, sx + sw, 60}, 12.5f, status_.server_mismatch ? kGold : kMuted, 1,
             DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  }
}

void LibraryWindow::show_packs(const std::string& id) {
  if (!packs_view_) return;
  if (page_ != Page::Packs) go(Page::Packs);
  packs_view_->open(id);
}

// After the first recording of a game that has a pack. It stays until it's answered.
void LibraryWindow::paint_offer() {
  const float W = cv_.width(), H = cv_.height(), w = std::min(W - 2 * kPad, 860.f);
  const D2D1_RECT_F r{(W - w) / 2, H - 112, (W + w) / 2, H - 22};
  cv_.fill({r.left - 6, r.top - 6, r.right + 6, r.bottom + 8}, 0x000000, 0.35f, 20);
  cv_.fill(r, kPanel2, 1, 16);
  cv_.stroke(r, kCyan, 0.55f, 16);
  cv_.hit(r, H_NONE);  // nothing behind it is clicked
  float x = r.right - 18;
  auto pill = [&](const std::wstring& t, int id, bool main) {
    const float tw = cv_.text_width(t, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 30;
    const D2D1_RECT_F b{x - tw, r.top + 28, x, r.top + 62};
    const bool hov = hover_id_ == id;
    if (main) cv_.hgrad(b, kCyan, kViolet, hov ? 1.f : 0.88f, 17);
    else cv_.fill(b, hov ? kPanel : kNight, 1, 17);
    cv_.stroke(b, 0xFFFFFF, hov ? 0.2f : 0.1f, 17);
    cv_.text(t, b, 13.5f, main ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, id);
    x -= tw + 10;
  };
  pill(L"Get the pack", H_OFFER_YES, true);
  pill(L"No thanks", H_OFFER_NO, false);
  cv_.text(L"There's a game pack for " + offer_.name, {r.left + 22, r.top + 16, x - 10, r.top + 42}, 16.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.para(L"It marks this in your next recordings by itself: " + offer_.tells + L".", {r.left + 22, r.top + 44, x - 10, r.bottom - 8}, 13, kMuted);
}

void LibraryWindow::paint_home() {
  const float W = cv_.width(), H = cv_.height();
  view_h_ = H - kHead;
  float y = kHead + 26 - scroll_;
  cv_.text(L"Your games", {kPad, y, W - kPad, y + 36}, 26, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 52;

  if (groups_.empty()) {
    D2D1_RECT_F box{kPad, y, W - kPad, y + 300};
    cv_.fill(box, kPanel, 1, 18);
    cv_.stroke(box, 0xFFFFFF, 0.07f, 18);
    draw_mark(cv_.rt(), {W / 2 - 74, y + 32, W / 2 + 74, y + 128});
    cv_.text(L"No recordings yet", {kPad, y + 138, W - kPad, y + 170}, 20, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.para(L"Start a game and Lobby Tapes records it by itself.\nPress Ctrl+Alt+M during a game "
             L"to mark a moment. Your recordings show up here when the game closes.",
             {W / 2 - 330, y + 178, W / 2 + 330, y + 260}, 14.5f, kMuted, 1, DWRITE_TEXT_ALIGNMENT_CENTER);
    content_h_ = 0;
    return;
  }

  const float tile_w = 360, tile_h = 236;
  const int cols = std::max(1, (int)((W - 2 * kPad + kGap) / (tile_w + kGap)));
  const float tw = (W - 2 * kPad - (cols - 1) * kGap) / cols, th = tw * tile_h / tile_w;
  for (int g = 0; g < (int)groups_.size(); ++g) {
    const auto& gr = groups_[g];
    const float tx = kPad + (g % cols) * (tw + kGap), ty = y + (g / cols) * (th + kGap);
    D2D1_RECT_F r{tx, ty, tx + tw, ty + th};
    const bool hov = hover_id_ == H_GAME && hover_arg_ == g;
    cv_.fill(r, kPanel, 1, 16);
    // Picture: the newest match that has one.
    bool pic = false;
    for (int i : gr.idx)
      if (!pic) pic = cv_.picture(thumb_of(entries_[i].folder, entries_[i].s), r, 16, hov ? 1.f : 0.85f);
    if (!pic) cv_.hgrad(r, 0x1C1836, 0x2A1F4F, 1, 16);
    cv_.fade({r.left, r.top + th * 0.35f, r.right, r.bottom}, kNight, 0, 0.92f, 16);
    cv_.stroke(r, hov ? kCyan : 0xFFFFFF, hov ? 0.8f : 0.08f, 16, hov ? 2.f : 1.f);

    // League: win rate chip.
    int wins = 0, losses = 0;
    for (int i : gr.idx) {
      auto res = js(entries_[i].stats, "result");
      wins += res == "Win";
      losses += res == "Lose";
    }
    if (wins + losses > 0) {
      auto chip = std::format(L"{}% wins", wins * 100 / (wins + losses));
      const float cw = cv_.text_width(chip, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 20;
      D2D1_RECT_F c{r.right - 14 - cw, r.top + 14, r.right - 14, r.top + 40};
      cv_.fill(c, kNight, 0.75f, 13);
      cv_.text(chip, c, 12.5f, wins >= losses ? kGreen : kGold, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD,
               DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    cv_.text(gr.name, {r.left + 20, r.bottom - 84, r.right - 20, r.bottom - 52}, 22, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const int n = (int)gr.idx.size();
    cv_.text(recordings_line(gr.id, gr.name, n), {r.left + 20, r.bottom - 52, r.right - 20, r.bottom - 32}, 14, kText, 0.85f);
    cv_.text(std::format(L"{} played \u00b7 last {}", hours(gr.total_ms), when(entries_[gr.idx.front()].s)),
             {r.left + 20, r.bottom - 32, r.right - 20, r.bottom - 12}, 12.5f, kMuted);
    cv_.hit(r, H_GAME, g);
  }
  const int rows = ((int)groups_.size() + cols - 1) / cols;
  y += rows * (th + kGap) + 10;

  // Storage
  D2D1_RECT_F st{kPad, y, W - kPad, y + 84};
  cv_.fill(st, kPanel, 1, 14);
  const double used = (double)total_bytes_ / (1024.0 * 1024 * 1024);
  const float frac = cap_gb_ > 0 ? (float)std::min(1.0, used / cap_gb_) : 0;
  cv_.text(L"This PC", {st.left + 20, st.top + 12, st.left + 300, st.top + 34}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(std::format(L"{} of your {} GB cap", gb(total_bytes_), cap_gb_), {st.left + 20, st.top + 12, st.right - 20, st.top + 34},
           13.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  D2D1_RECT_F bar{st.left + 20, st.top + 46, st.right - 20, st.top + 56};
  cv_.fill(bar, 0xFFFFFF, 0.08f, 5);
  if (frac > 0) cv_.hgrad({bar.left, bar.top, bar.left + (bar.right - bar.left) * frac, bar.bottom}, kCyan,
                          frac > 0.85f ? kGold : kViolet, 1, 5);
  cv_.text(std::format(L"{} recordings", entries_.size()), {st.left + 20, st.top + 60, st.right - 20, st.top + 80}, 12, kMuted);
  y += 84 + 30;
  content_h_ = y + scroll_ - kHead;
}

void LibraryWindow::paint_game() {
  const Group* g = group();
  if (!g) return;
  const float W = cv_.width(), H = cv_.height();
  view_h_ = H - kHead;
  float y = kHead + 18 - scroll_;

  // Back + banner
  D2D1_RECT_F back{kPad, y, kPad + 120, y + 30};
  cv_.text(L"\u2039  All games", back, 14, hover_id_ == H_BACK ? kCyan : kMuted);
  cv_.hit(back, H_BACK);
  y += 40;
  D2D1_RECT_F ban{kPad, y, W - kPad, y + 190};
  banner_ = ban;
  cv_.fill(ban, kPanel, 1, 18);
  if (!cv_.picture(thumb_of(entries_[g->idx.front()].folder, entries_[g->idx.front()].s), ban, 18, 0.55f))
    cv_.hgrad(ban, 0x1C1836, 0x2A1F4F, 1, 18);
  cv_.fade(ban, kNight, 0.1f, 0.9f, 18);
  cv_.text(g->name, {ban.left + 26, ban.top + 22, ban.right - 26, ban.top + 64}, 32, kText, 1, DWRITE_FONT_WEIGHT_BOLD);

  // Stats chips across the banner.
  int wins = 0, losses = 0;
  int64_t k = 0, d = 0, a = 0, with_stats = 0;
  std::map<std::string, int> champs;
  for (int i : g->idx) {
    const auto& st = entries_[i].stats;
    auto res = js(st, "result");
    wins += res == "Win";
    losses += res == "Lose";
    if (shows_kda(st)) {
      ++with_stats;
      k += ji(st, "kills"); d += ji(st, "deaths"); a += ji(st, "assists");
      champs[narrow(headline(st))]++;
    }
  }
  std::vector<std::pair<std::wstring, std::wstring>> chips;
  chips.push_back({L"Recordings", std::to_wstring(g->idx.size())});
  chips.push_back({L"Time played", hours(g->total_ms)});
  if (wins + losses) chips.push_back({L"Wins \u2013 losses", std::format(L"{} \u2013 {}  ({}%)", wins, losses, wins * 100 / (wins + losses))});
  if (with_stats) {
    chips.push_back({L"Average KDA", std::format(L"{:.1f} / {:.1f} / {:.1f}", k / (double)with_stats, d / (double)with_stats,
                                                 a / (double)with_stats)});
    auto fav = std::max_element(champs.begin(), champs.end(), [](auto& x, auto& y) { return x.second < y.second; });
    chips.push_back({g->id == "cs2" ? L"Most played map" : L"Most played", std::format(L"{} ({})", w(fav->first), fav->second)});
  }
  float cx = ban.left + 26;
  for (auto& [label, value] : chips) {
    const float cw = std::max(cv_.text_width(value, 18, DWRITE_FONT_WEIGHT_SEMI_BOLD), cv_.text_width(label, 12)) + 32;
    if (cx + cw > ban.right - 20) break;
    D2D1_RECT_F c{cx, ban.bottom - 82, cx + cw, ban.bottom - 22};
    cv_.fill(c, kNight, 0.7f, 12);
    cv_.text(label, {c.left + 16, c.top + 8, c.right - 10, c.top + 26}, 12, kMuted);
    cv_.text(value, {c.left + 16, c.top + 26, c.right - 10, c.bottom - 6}, 18, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cx += cw + 10;
  }
  y += 190 + 28;

  cv_.text(recordings_line(g->id, g->name, (int)g->idx.size()), {kPad, y, W - kPad, y + 30}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 42;
  const float card_w = 300;
  const int cols = std::max(1, (int)((W - 2 * kPad + kGap) / (card_w + kGap)));
  const float cw = (W - 2 * kPad - (cols - 1) * kGap) / cols, pic_h = cw * 9 / 16, ch = pic_h + 74;
  for (int n = 0; n < (int)g->idx.size(); ++n) {
    const int i = g->idx[n];
    const Entry& e = entries_[i];
    const float x0 = kPad + (n % cols) * (cw + kGap), y0 = y + (n / cols) * (ch + kGap);
    if (y0 > H || y0 + ch < kHead) { cv_.hit({x0, y0, x0 + cw, y0 + ch}, H_MATCH, i); continue; }
    D2D1_RECT_F card{x0, y0, x0 + cw, y0 + ch}, pic{x0, y0, x0 + cw, y0 + pic_h};
    const bool hov = hover_id_ == H_MATCH && hover_arg_ == i;
    cv_.fill(card, hov ? kPanel2 : kPanel, 1, 14);
    if (!cv_.picture(thumb_of(e.folder, e.s), pic, 14)) {
      cv_.hgrad(pic, 0x1C1836, 0x2A1F4F, 1, 14);
      draw_mark(cv_.rt(), {x0 + cw / 2 - 24, y0 + pic_h / 2 - 24, x0 + cw / 2 + 24, y0 + pic_h / 2 + 24}, 0.5f);
    }
    cv_.stroke(card, hov ? kCyan : 0xFFFFFF, hov ? 0.8f : 0.07f, 14, hov ? 2.f : 1.f);
    // Result chip and length on the picture.
    auto res = result_text(e.stats);
    if (!res.empty()) {
      D2D1_RECT_F c{x0 + 10, y0 + 10, x0 + 62, y0 + 34};
      cv_.fill(c, res == L"WIN" ? kGreen : kRed, 0.92f, 6);
      cv_.text(res, c, 12, 0x0D0B1C, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (e.s.state == SessionState::Recording) {
      D2D1_RECT_F c{x0 + 10, y0 + 10, x0 + 110, y0 + 34};
      cv_.fill(c, kRed, 0.92f, 6);
      cv_.text(L"RECORDING", c, 12, kText, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    auto len = w(format_duration(e.s.duration_ms()));
    const float lw = cv_.text_width(len, 12.5f) + 14;
    D2D1_RECT_F lc{x0 + cw - 10 - lw, y0 + pic_h - 32, x0 + cw - 10, y0 + pic_h - 10};
    cv_.fill(lc, kNight, 0.8f, 6);
    cv_.text(len, lc, 12.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);

    // Its original is on the crew's server, from LAN Mode.
    if (sent_in_lan(e.s)) {
      const float tw = cv_.text_width(L"LAN", 10.5f, DWRITE_FONT_WEIGHT_BOLD) + 12;
      cv_.tag(x0 + cw - 10 - tw, y0 + 22, L"LAN", kCyan, true);
    }

    const std::wstring champ = shows_kda(e.stats) ? headline(e.stats) : L"";
    cv_.text(champ.empty() ? w(e.s.game_name) : champ, {x0 + 14, y0 + pic_h + 10, x0 + cw - 120, y0 + pic_h + 36}, 16, kText,
             1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (!champ.empty())
      cv_.text(kda_text(e.stats), {x0 + cw - 130, y0 + pic_h + 10, x0 + cw - 14, y0 + pic_h + 36}, 15, kText, 1,
               DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    int hl = (int)std::count_if(e.s.highlights.begin(), e.s.highlights.end(), [](auto& h) { return h.kept; });
    cv_.text(std::format(L"{} \u00b7 {} markers \u00b7 {} highlight{}", when(e.s), e.s.markers.size(), hl, hl == 1 ? L"" : L"s"),
             {x0 + 14, y0 + pic_h + 38, x0 + cw - 14, y0 + pic_h + 60}, 12.5f, kMuted);
    cv_.hit(card, H_MATCH, i);
  }
  const int rows = ((int)g->idx.size() + cols - 1) / cols;
  y += rows * (ch + kGap) + 20;
  content_h_ = y + scroll_ - kHead;
}

void LibraryWindow::paint_timeline(Canvas& c, D2D1_RECT_F r, const Entry& e) {
  const int64_t dur = std::max<int64_t>(1, e.s.duration_ms());
  timeline_ = r;
  timeline_ms_ = dur;
  auto xat = [&](int64_t ms) { return r.left + (r.right - r.left) * (float)std::clamp<double>((double)ms / dur, 0, 1); };
  const float mid = (r.top + r.bottom) / 2;
  // Track, highlight windows, played part.
  c.fill({r.left, mid - 3, r.right, mid + 3}, 0xFFFFFF, 0.1f, 3);
  for (auto& h : e.s.highlights)
    if (h.kept) c.fill({xat(h.start_ms), r.top + 4, std::max(xat(h.end_ms), xat(h.start_ms) + 3), r.bottom - 4}, kViolet, 0.28f, 4);
  int64_t pos = -1;
  if (player_.is_open()) {
    pos = pos_ms();
    c.hgrad({r.left, mid - 3, xat(pos), mid + 3}, kCyan, kViolet, 1, 3);
  }
  // Markers: deaths low, everything else high, so they don't hide each other.
  const Marker* closest = nullptr;
  float closest_d = 8;
  for (auto& m : e.s.markers) {
    const float x = xat(m.time_ms);
    const bool low = marker_color(m) == kRed;
    const float cy = low ? mid + 9 : mid - 9;
    c.line({x, mid}, {x, cy}, marker_color(m), 0.6f, 1.5f);
    c.circle({x, cy}, m.weight == "high" ? 5.5f : 4.f, marker_color(m));
    const float dd = std::fabs(mouse_x_ - x);
    if (hover_id_ == H_TIMELINE && dd < closest_d) { closest_d = dd; closest = &m; }
  }
  // Friends' kills: small diamonds in their colour, under your own marks.
  const auto ms = mates();
  int closest_kill = -1;
  for (int i = 0; i < (int)kills_.size(); ++i) {
    const float x = xat(kills_[(size_t)i].t), y = r.bottom - 1;
    const float dd = std::fabs(mouse_x_ - x);
    if (hover_id_ == H_TIMELINE && mouse_y_ > mid + 12 && dd < 8 && (closest_kill < 0 || dd < std::fabs(mouse_x_ - xat(kills_[(size_t)closest_kill].t)))) closest_kill = i;
    c.fill({x - 2, y - 5, x + 2, y + 5}, ms[(size_t)kills_[(size_t)i].mate].color, 0.95f, 1.5f);
  }
  hover_kill_ = clip_.on ? -1 : closest_kill;
  if (clip_.on) {  // where the clip is in all of it
    const float a = xat(clip_.edit.in()), b = std::max(xat(clip_.edit.out()), a + 7);
    c.fill({a, r.top + 1, b, r.bottom - 1}, kCyan, 0.18f, 5);
    c.stroke({a, r.top + 1, b, r.bottom - 1}, kCyan, 1, 5, 2);
  }
  if (pos >= 0) {
    const float x = xat(pos);
    const bool held = drag_ == D_LINE;
    c.line({x, r.top - 1}, {x, r.bottom + 1}, 0xFFFFFF, 1, held ? 3.f : 2.f);
    if (hover_id_ == H_TIMELINE || held) c.circle({x, mid}, held ? 8.f : 6.5f, 0xFFFFFF);  // it can be picked up
  }
  c.hit(r, H_TIMELINE);
  // Hover: time under the mouse, and the marker if close.
  if ((hover_id_ == H_TIMELINE || drag_ == D_LINE) && mouse_x_ >= r.left) {
    const int64_t t = time_at(mouse_x_);
    std::wstring tip = closest_kill >= 0 ? w(format_duration(kills_[(size_t)closest_kill].t)) + L"  " + ms[(size_t)kills_[(size_t)closest_kill].mate].name + L" \u00b7 " + kills_[(size_t)closest_kill].label
                       : closest ? w(format_duration(closest->time_ms)) + L"  " + w(closest->label) : w(format_duration(t));
    const float tw = c.text_width(tip, 12.5f) + 18;
    const float mx = std::clamp(mouse_x_, r.left, r.right), tx = std::clamp(mx - tw / 2, r.left, r.right - tw);
    // Between the video and the markers: the video is a window of its own, so whatever reaches into it is hidden.
    D2D1_RECT_F tr{tx, r.top - 20, tx + tw, r.top + 2};
    c.fill(tr, kPanel2, 0.97f, 6);
    c.stroke(tr, 0xFFFFFF, 0.12f, 6);
    c.text(tip, tr, 12.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (!drag_) c.line({mx, r.top + 2}, {mx, r.bottom - 2}, kText, 0.35f, 1);
  }
}

void LibraryWindow::point_at_timeline(float part) {
  hover_id_ = part < 0 ? 0 : H_TIMELINE;
  hover_arg_ = 0;
  mouse_x_ = timeline_.left + (timeline_.right - timeline_.left) * part;
  mouse_y_ = (timeline_.top + timeline_.bottom) / 2;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::paint_match() {
  const Entry* e = match();
  const Group* g = group();
  if (!e) return;
  measure_tracks();  // once for each recording: how loud its tracks are
  e = match();
  if (full_ || full_demo_) return paint_full(*e);
  if (clip_.on) return paint_clip(*e);
  const float W = cv_.width(), H = cv_.height();
  const json& st = e->stats;
  float y = kHead + 18;

  D2D1_RECT_F back{kPad, y, kPad + 360, y + 30};
  cv_.text(L"\u2039  " + (g ? g->name : std::wstring(L"Back")), back, 14, hover_id_ == H_BACK ? kCyan : kMuted);
  cv_.hit({kPad, y, kPad + 40 + cv_.text_width(g ? g->name : L"Back", 14), y + 30}, H_BACK);
  y += 36;
  const std::wstring champ = shows_kda(st) ? headline(st) : L"";
  std::wstring title = champ.empty() ? w(e->s.game_name) : champ;
  auto res = js(st, "result");
  if (res == "Win") title += L" \u2014 Victory";
  if (res == "Lose") title += L" \u2014 Defeat";
  if (res == "Tie") title += L" \u2014 Draw";
  {
    // Keep: protects the match from the storage cap and from compression.
    const float right = W - kPad - 340 - 24;
    const std::wstring kt = e->s.kept ? L"\u2605  Kept" : L"\u2606  Keep";
    const float kw = cv_.text_width(kt, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 30;
    D2D1_RECT_F kb{right - kw, y + 6, right, y + 38};
    const bool hov = hover_id_ == H_KEEP;
    cv_.fill(kb, hov ? kPanel2 : kPanel, 1, 16);
    cv_.stroke(kb, e->s.kept ? kGold : 0xFFFFFF, e->s.kept ? 0.8f : (hov ? 0.25f : 0.1f), 16);
    cv_.text(kt, kb, 13.5f, e->s.kept ? kGold : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(kb, H_KEEP);
    cv_.text(title, {kPad, y, kb.left - 12, y + 40}, 28, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  }
  std::wstring sub = when(e->s) + L" \u00b7 " + w(format_duration(e->s.duration_ms()));
  if (e->s.extra.contains("archive") && e->s.extra["archive"].contains("codec"))
    sub += L" \u00b7 compressed to " + w(js(e->s.extra["archive"], "codec"));
  cv_.text(sub, {kPad, y + 40, W - 420, y + 62}, 14, kMuted);
  if (e->s.extra.contains("lan")) {
    const float tx = kPad + std::min(cv_.text_width(sub, 14), W - 420 - kPad) + 10;
    const bool sent = sent_in_lan(e->s), waits = waits_for_lan(e->s, unix_ms());
    if (sent || waits) {
      const float tw = cv_.tag(tx, y + 51, L"LAN", sent ? kCyan : kGold);
      cv_.text(sent ? L"Full quality is on the crew\u2019s server" : L"Waiting to go to the crew\u2019s server", {tx + tw + 8, y + 40, W - 200, y + 62}, 13, kMuted);
    }
  }
  y += 76;

  // Left column: video, controls + timeline, frames. Right column: stats, markers, actions.
  const float right_w = 340, left_w = W - kPad * 2 - right_w - 24;
  const bool frames = !(multicam_ && grid_);  // the space goes to everyone's view then
  const float frames_h = frames ? (left_w - 7 * 8) / 8 * 9 / 16 + 26 : 0.f;
  const auto views = angles();
  const float views_h = views.empty() || multicam_ ? 0.f : 42.f;
  // The crew panel gets its place next to it, unless the window is really small.
  const float room_w = left_w >= 760 ? left_w - 276 : left_w;
  const float vid_h = std::max(160.f, std::min((multicam_ && grid_ ? left_w : room_w) * 9 / 16, H - y - 30 - 96 - frames_h - 20 - views_h));
  const float vid_w = std::min(left_w, vid_h * 16 / 9);
  const bool panel = left_w - vid_w >= 230;
  video_ = {kPad, y, kPad + vid_w, y + vid_h};
  kills_ = mate_kills(mates());
  const bool all = multicam_ && (grid_ || !panel);  // everyone the same size, over the whole width
  if (all) paint_multicam({kPad, y, kPad + left_w, y + vid_h}, true);
  else {
  cv_.fill(video_, 0x000000, 1, 12);
  if (demo_here_ && multicam_) paint_tile(cv_, video_, angle_id_);
  else if (!player_.is_open()) {
    if (!cv_.picture(thumb_of(e->folder, e->s), video_, 12, 0.75f)) cv_.hgrad(video_, 0x1C1836, 0x2A1F4F, 1, 12);
    const D2D1_POINT_2F c{(video_.left + video_.right) / 2, (video_.top + video_.bottom) / 2};
    const bool hov = hover_id_ == H_PLAY;
    cv_.circle(c, hov ? 40.f : 36.f, kNight, 0.8f);
    draw_play(cv_.rt(), {c.x - 20, c.y - 20, c.x + 20, c.y + 20});
    cv_.hit(video_, H_PLAY);
  }
  }
  // Space beside the video (a wide window with a 16:9 picture): who else of the crew was there.
  crew_box_ = {};
  if (!all && panel) paint_crew({video_.right + 16, video_.top, kPad + left_w, video_.bottom}, *e, true);
  y += vid_h + 22;  // room for the timeline's label, see paint_timeline

  // Controls
  float cx = kPad;
  const bool steps = left_w >= 600;  // in a really small window the arrow keys still do it
  const auto step = [&](int s) {
    const D2D1_RECT_F b{cx, y + 2, cx + 36, y + 38};
    const bool hov = hover_id_ == H_STEP && hover_arg_ == s;
    cv_.fill(b, hov ? kPanel2 : kPanel, 1, 18);
    cv_.text(s < 0 ? L"\u2212" L"10" : L"+10", b, 12.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, H_STEP, s);
    cx += 42;
  };
  if (steps) step(-10);
  D2D1_RECT_F pb{cx, y, cx + 40, y + 40};
  cx += 46;
  cv_.fill(pb, hover_id_ == H_PLAY ? kPanel2 : kPanel, 1, 20);
  if (player_.is_open() && player_.playing()) {
    cv_.fill({pb.left + 14, pb.top + 12, pb.left + 18, pb.bottom - 12}, kText);
    cv_.fill({pb.left + 22, pb.top + 12, pb.left + 26, pb.bottom - 12}, kText);
  } else {
    draw_play(cv_.rt(), {pb.left + 9, pb.top + 9, pb.left + 31, pb.top + 31});
  }
  cv_.hit(pb, H_PLAY);
  if (steps) step(10);
  const std::wstring clock = (player_.is_open() ? w(format_duration(pos_ms())) + L" / " : L"") + w(format_duration(e->s.duration_ms()));
  cx += 6;
  cv_.text(clock, {cx, y, cx + 112, y + 40}, 13, kMuted);
  cx += e->s.duration_ms() >= 3'600'000 ? 112.f : 90.f;
  paint_timeline(cv_, {cx, y + 2, kPad + left_w, y + 38}, *e);
  y += 48;
  auto small_btn = [&](float x, float yy, const std::wstring& t, int id, bool accent = false) {
    const float bw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
    D2D1_RECT_F b{x, yy, x + bw, yy + 28};
    const bool hov = hover_id_ == id;
    if (accent) cv_.hgrad(b, kCyan, kViolet, hov ? 1.f : 0.85f, 14);
    else cv_.fill(b, hov ? kPanel2 : kPanel, 1, 14);
    cv_.stroke(b, 0xFFFFFF, hov ? 0.2f : 0.09f, 14);
    cv_.text(t, b, 13, accent ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, id);
    return bw;
  };
  // Which audio track you hear (your own recording only; a friend's view has one).
  if (angle_id_.empty() && e->s.tracks.size() > 1) {
    const std::wstring t = L"\u266a " + w(e->s.tracks[std::min<size_t>(audio_, e->s.tracks.size() - 1)].name) + L"  \u25be";
    const float tw = std::min(160.f, cv_.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 22);
    audio_btn_ = {kPad, y - 4, kPad + tw, y + 24};
    const bool hov = hover_id_ == H_AUDIO;
    cv_.fill(audio_btn_, hov ? kPanel2 : kPanel, 1, 14);
    cv_.stroke(audio_btn_, 0xFFFFFF, hov ? 0.2f : 0.09f, 14);
    cv_.text(t, {audio_btn_.left + 10, audio_btn_.top, audio_btn_.right - 8, audio_btn_.bottom}, 12.5f, kText, 1,
             DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.hit(audio_btn_, H_AUDIO);
  }
  {
    // Buttons on the right, and what the colours on the timeline mean.
    float bx = kPad + left_w;
    auto right_btn = [&](const std::wstring& t, int id) {
      bx -= cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      small_btn(bx, y - 4, t, id);
      bx -= 8;
    };
    if (e->s.state != SessionState::Recording) right_btn(L"\u2702  Make a clip", H_CLIP_MODE);
    if (e->s.state != SessionState::Recording) right_btn(L"Full screen", H_FULL);
    float lx = kPad + 170;
    for (auto [c, t] : std::initializer_list<std::pair<UINT32, const wchar_t*>>{
             {kCyan, L"Kills"}, {kBlue, L"Assists"}, {kRed, L"Deaths"}, {kGold, L"Objectives"}, {kPink, L"Your marks"},
             {kViolet, L"Highlights"}}) {
      if (lx + 14 + cv_.text_width(t, 12) > bx - 6) break;
      cv_.circle({lx + 5, y + 10}, 4.5f, c);
      cv_.text(t, {lx + 14, y, lx + 120, y + 20}, 12, kMuted);
      lx += cv_.text_width(t, 12) + 30;
    }
  }
  y += 34;

  // Friends' views of the same match, kept in sync by start time.
  if (views_h > 0) {
    float ax = kPad;
    cv_.text(L"Views", {ax, y, ax + 60, y + 30}, 13, kMuted);
    ax += 52;
    float end = kPad + left_w;
    if (!panel) {  // a small window: the panel is a tab on the right, so the button stands here too
      const std::wstring t = L"\u25b6  Multicam";
      const float cw = cv_.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      pill({end - cw, y, end, y + 30}, t, H_MULTICAM, 0, true);
      end -= cw + 8;
    }
    auto chip = [&](const std::wstring& t, int arg, bool active) {
      const float cw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      if (ax + cw > end) return;  // no room: it's in the crew panel too
      D2D1_RECT_F c{ax, y, ax + cw, y + 30};
      const bool hov = hover_id_ == H_ANGLE && hover_arg_ == arg;
      if (active) cv_.hgrad(c, kCyan, kViolet, 1, 15);
      else cv_.fill(c, hov ? kPanel2 : kPanel, 1, 15);
      cv_.stroke(c, 0xFFFFFF, hov ? 0.22f : 0.09f, 15);
      cv_.text(t, c, 13, active ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      cv_.hit(c, H_ANGLE, arg);
      ax += cw + 8;
    };
    chip(L"You", 0, angle_id_.empty());
    for (int i = 0; i < (int)views.size(); ++i) {
      const auto& v = crew().videos[views[i].video];
      if (parts_of(views[i].video).front() != views[i].video) continue;  // the rest of an original in more parts
      std::wstring t = views[i].name;
      if (auto d = hub_->transfers().find(v.id); d && d->state < Transfer::Done) t += std::format(L"  {}%", d->total > 0 ? d->done * 100 / d->total : 0);
      else if (!views[i].cached) t += L"  \u2193";
      const bool on = v.id == angle_id_ && player_.is_open();
      chip(t, i + 1, on);
    }
    y += views_h;
  }

  // Frames strip
  if (frames && e->s.extra.contains("thumbs") && e->s.extra["thumbs"].is_array()) {
    const auto& th = e->s.extra["thumbs"];
    const int n = std::min<int>(8, (int)th.size());
    const float fw = (left_w - 7 * 8) / 8, fh = fw * 9 / 16;
    for (int i = 0; i < n; ++i) {
      const auto& t = th[i];
      D2D1_RECT_F fr{kPad + i * (fw + 8), y, kPad + i * (fw + 8) + fw, y + fh};
      const int64_t tm = ji(t, "time_ms");
      const bool hov = hover_id_ == H_FRAME && hover_arg_ == (int)tm;
      if (!cv_.picture(fs::path(e->folder) / widen(js(t, "file")), fr, 8, hov ? 1.f : 0.85f)) cv_.fill(fr, kPanel, 1, 8);
      if (hov) cv_.stroke(fr, kCyan, 0.9f, 8, 2);
      auto lbl = js(t, "label");
      cv_.text(w(format_duration(tm)) + (lbl.empty() ? L"" : L"  " + w(lbl)), {fr.left, fr.bottom + 2, fr.right, fr.bottom + 22},
               11.5f, lbl.empty() ? kMuted : kText);
      cv_.hit(fr, H_FRAME, (int)tm);
    }
  }

  // Right column
  const float rx = W - kPad - right_w;
  float ry = kHead + 18 + 36;
  D2D1_RECT_F card{rx, ry, rx + right_w, ry + 0};
  float cy = ry + 18;
  auto row = [&](const std::wstring& k, const std::wstring& v) {
    cv_.text(k, {rx + 20, cy, rx + 150, cy + 22}, 13.5f, kMuted);
    cv_.text(v, {rx + 150, cy, rx + right_w - 20, cy + 22}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL,
             DWRITE_TEXT_ALIGNMENT_TRAILING);
    cy += 26;
  };
  // Draw content first to measure, then the card behind it would need two passes: use a fixed height.
  const bool has_stats = !champ.empty();
  // What a game pack counted, in its own words.
  std::vector<std::pair<std::wstring, std::wstring>> counted;
  if (!has_stats && e->s.extra.contains("pack") && st.is_object())
    for (auto& [k, v] : st.items()) {
      if (k == "result" || k == "won" || counted.size() == 7 || !(v.is_number() || v.is_string())) continue;
      std::string name = k;
      std::replace(name.begin(), name.end(), '_', ' ');
      if (name.ends_with(" kmh")) name.replace(name.size() - 3, 3, "(km/h)");
      if (name[0] >= 'a' && name[0] <= 'z') name[0] -= 32;
      counted.push_back({w(name), v.is_string() ? w(v.get<std::string>()) : v.is_number_integer() ? std::to_wstring(v.get<int64_t>()) : std::format(L"{:.1f}", v.get<double>())});
    }
  const float card_h = has_stats ? 300 : 170 + 26.f * (float)counted.size();
  card.bottom = ry + card_h;
  cv_.fill(card, kPanel, 1, 14);
  if (has_stats) {
    cv_.text(kda_text(st), {rx + 20, cy, rx + right_w - 20, cy + 40}, 30, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
    const double ratio = (ji(st, "kills") + ji(st, "assists")) / (double)std::max<int64_t>(1, ji(st, "deaths"));
    cv_.text(std::format(L"{:.2f} KDA", ratio), {rx + 20, cy, rx + right_w - 20, cy + 40}, 15, ratio >= 3 ? kCyan : kMuted,
             1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    cy += 50;
    if (st.contains("map")) {  // Counter-Strike 2
      if (st.contains("rounds_won"))
        row(L"Score", std::format(L"{} \u2013 {}", ji(st, "rounds_won"), ji(st, "rounds_lost")));
      if (auto kills = ji(st, "kills"))
        row(L"Headshots", std::format(L"{}  ({}%)", ji(st, "headshots"), ji(st, "headshots") * 100 / kills));
      row(L"MVPs", std::to_wstring(ji(st, "mvps")));
      auto side = js(st, "team");
      if (!side.empty()) row(L"Last side", side == "CT" ? L"Counter-Terrorists" : L"Terrorists");
      auto mode = js(st, "mode");
      if (!mode.empty()) row(L"Mode", mode == "competitive" ? L"Competitive" : mode == "premier" ? L"Premier"
                                      : mode == "casual" ? L"Casual" : mode == "deathmatch" ? L"Deathmatch"
                                      : mode == "scrimcomp2v2" ? L"Wingman" : w(mode));
    } else {
    if (auto tk = ji(st, "team_kills"))
      row(L"Kill participation", std::format(L"{}%", (ji(st, "kills") + ji(st, "assists")) * 100 / tk));
    const double mins = std::max(1.0, (ji(st, "game_time_s") ? ji(st, "game_time_s") : e->s.duration_ms() / 1000) / 60.0);
    if (st.contains("cs")) row(L"CS", std::format(L"{}  ({:.1f}/min)", ji(st, "cs"), ji(st, "cs") / mins));
    if (st.contains("wards")) row(L"Vision score", std::to_wstring(ji(st, "wards")));
    if (st.contains("level")) row(L"Level", std::to_wstring(ji(st, "level")));
    if (st.contains("matches")) row(L"Matches", std::format(L"{}, {} won", ji(st, "matches"), ji(st, "matches won")));
    auto mode = js(st, "mode");
    if (!mode.empty()) row(L"Mode", mode == "CLASSIC" ? L"Summoner's Rift" : mode == "ARAM" ? L"ARAM" : w(mode));
    }
  }
  for (auto& [k, v] : counted) row(k, v);
  row(L"Length", w(format_duration(e->s.duration_ms())));
  row(L"Size on disk", gb(e->bytes));
  if (!e->s.files.empty())
    row(L"Video", std::format(L"{}x{} \u00b7 {}", e->s.files.back().width, e->s.files.back().height, w(e->s.encoder)));
  row(L"Recorded by", w(e->s.app_build.substr(0, e->s.app_build.find(" ("))));  // "0.1.0 build 53"
  ry += card_h + 14;

  // Actions
  const float bw = (right_w - 16) / 3;
  int bi = 0;
  for (auto [t, id] : std::initializer_list<std::pair<const wchar_t*, int>>{
           {L"Open in player", H_EXTERNAL}, {L"Show in folder", H_FOLDER}, {L"Delete", H_DELETE}}) {
    D2D1_RECT_F b{rx + bi * (bw + 8), ry, rx + bi * (bw + 8) + bw, ry + 34};
    const bool hov = hover_id_ == id;
    cv_.fill(b, hov ? kPanel2 : kPanel, 1, 8);
    cv_.stroke(b, id == H_DELETE && hov ? kRed : 0xFFFFFF, hov ? 0.5f : 0.08f, 8);
    cv_.text(t, b, 13, id == H_DELETE && hov ? kRed : kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, id);
    ++bi;
  }
  ry += 48;

  // Tabs: markers, or highlights & clips. Both scroll on their own.
  const json clips = e->s.extra.contains("clips") && e->s.extra["clips"].is_array() ? e->s.extra["clips"] : json::array();
  const json& waiting = waiting_in(e->s);
  {
    float tx = rx;
    if (panel && tab_ == 2) tab_ = 0;
    const std::wstring tabs[3] = {std::format(L"Markers ({})", e->s.markers.size()),
                                  std::format(L"{} ({})", panel ? L"Highlights & clips" : L"Clips", e->s.highlights.size() + clips.size() + waiting.size()),
                                  std::format(L"Crew ({})", mates().size())};
    for (int t = 0; t < (panel ? 2 : 3); ++t) {  // the crew has its own place beside the video, if there's room
      const float tw = cv_.text_width(tabs[t], 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 4;
      D2D1_RECT_F tr{tx, ry, tx + tw, ry + 26};
      cv_.text(tabs[t], tr, 14, tab_ == t ? kText : (hover_id_ == H_TAB && hover_arg_ == t ? kText : kMuted), 1,
               DWRITE_FONT_WEIGHT_SEMI_BOLD);
      if (tab_ == t) cv_.hgrad({tr.left, tr.bottom, tr.right, tr.bottom + 2}, kCyan, kViolet, 1, 1);
      cv_.hit(tr, H_TAB, t);
      tx += tw + 18;
    }
  }
  ry += 34;
  if (tab_ == 2) {
    markers_box_ = {};
    paint_crew({rx, ry, rx + right_w, H - 18}, *e, false);
    return;
  }
  if (tab_ == 1) {
    markers_box_ = {rx, ry, rx + right_w, H - 18};
    cv_.fill(markers_box_, kPanel, 1, 12);
    cv_.push_clip(markers_box_);
    float my = ry + 8 - marker_scroll_;
    auto clip_row = [&](const std::wstring& title, const std::wstring& sub, float text_w, auto&& buttons) {
      cv_.text(title, {rx + 14, my, rx + right_w - text_w, my + 22}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(sub, {rx + 14, my + 22, rx + right_w - text_w, my + 40}, 12, kMuted);
      buttons(my);
      my += 50;
    };
    auto row_btn = [&](float x, float yy, const std::wstring& t, int id, int arg, bool accent) {
      const float bw = cv_.text_width(t, 12.5f) + 20;
      D2D1_RECT_F b{x - bw, yy + 6, x, yy + 32};
      const bool hov = hover_id_ == id && hover_arg_ == arg;
      if (accent) cv_.hgrad(b, kCyan, kViolet, hov ? 1.f : 0.8f, 13);
      else cv_.fill(b, hov ? kPanel2 : kNight, 1, 13);
      cv_.text(t, b, 12.5f, accent ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      if (b.top > markers_box_.top && b.bottom < markers_box_.bottom) cv_.hit(b, id, arg);
      return bw;
    };
    for (int i = 0; i < (int)waiting.size(); ++i)
      clip_row(L"\u2702 " + w(js(waiting[(size_t)i], "label")), wait_text(waiting[(size_t)i]), 190, [&](float yy) {
        float bx = rx + right_w - 14;
        if (making_waiting_) return;
        bx -= row_btn(bx, yy, L"Cancel", H_WAIT_DROP, i, false) + 6;
        row_btn(bx, yy, L"Save now", H_WAIT_NOW, i, false);
      });
    if (e->s.highlights.empty() && clips.empty() && waiting.empty())
      cv_.para(L"No highlights yet. Kills, multikills, objectives and your own marks make highlights. "
               L"Or use \u2702 Make a clip under the timeline.",
               {rx + 16, ry + 14, rx + right_w - 16, ry + 90}, 13, kMuted);
    for (int i = 0; i < (int)e->s.highlights.size(); ++i) {
      const auto& hl = e->s.highlights[i];
      const bool saved = !hl.file.empty() && fs::exists(fs::path(e->folder) / widen(hl.file));
      clip_row(w(hl.label.empty() ? "Highlight" : hl.label),
               w(format_duration(hl.start_ms)) + L" \u2013 " + w(format_duration(hl.end_ms)) + L"  \u00b7  " +
                   w(format_duration(hl.end_ms - hl.start_ms)), 120,
               [&](float yy) {
                 if (saved) cv_.text(L"Saved \u2713", {rx + right_w - 110, yy + 6, rx + right_w - 14, yy + 32}, 12.5f, kGreen, 1,
                                     DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
                 else row_btn(rx + right_w - 14, yy, L"Save clip", H_HL_SAVE, i, true);
               });
    }
    for (int i = 0; i < (int)clips.size(); ++i) {
      const auto& c = clips[i];
      clip_row(L"\u2702 " + w(js(c, "label")),
               w(format_duration(ji(c, "start_ms"))) + L" \u2013 " + w(format_duration(ji(c, "end_ms"))) + L"  \u00b7  " +
                   fs::path(widen(js(c, "file"))).filename().wstring(), 215,
               [&](float yy) {
                 float bx = rx + right_w - 14;
                 bx -= row_btn(bx, yy, L"Show", H_CLIP_SHOW, i, false) + 6;
                 bx -= row_btn(bx, yy, L"Play", H_CLIP_PLAY, i, false) + 6;
                 if (hub_) {
                   const std::wstring st = share_state(c);
                   if (st.empty()) row_btn(bx, yy, L"Share", H_CLIP_SHARE, i, true);
                   else cv_.text(st, {bx - 74, yy + 6, bx, yy + 32}, 12.5f, kGreen, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
                 }
               });
    }
    cv_.pop_clip();
    marker_content_h_ = (e->s.highlights.size() + clips.size() + waiting.size()) * 50.f + 16;
    return;
  }
  markers_box_ = {rx, ry, rx + right_w, H - 18};
  cv_.fill(markers_box_, kPanel, 1, 12);
  cv_.push_clip(markers_box_);
  float my = ry + 6 - marker_scroll_;
  if (e->s.markers.empty())
    cv_.para(L"No markers in this one. Press Ctrl+Alt+M in a game to mark a moment.",
             {rx + 16, ry + 14, rx + right_w - 16, ry + 80}, 13, kMuted);
  for (auto& m : e->s.markers) {
    D2D1_RECT_F r{rx + 6, my, rx + right_w - 6, my + 30};
    if (r.bottom > ry && r.top < markers_box_.bottom) {
      const bool hov = hover_id_ == H_MARKER && hover_arg_ == (int)std::max<int64_t>(0, m.time_ms - 3000);
      if (hov) cv_.fill(r, kPanel2, 1, 6);
      cv_.text(w(format_duration(m.time_ms)), {r.left + 10, r.top, r.left + 70, r.bottom}, 13, kMuted);
      cv_.circle({r.left + 80, (r.top + r.bottom) / 2}, 4.5f, marker_color(m));
      cv_.text(w(m.label), {r.left + 94, r.top, r.right - 30, r.bottom}, 13.5f, kText);
      if (m.weight == "high") cv_.text(L"\u2605", {r.right - 28, r.top, r.right - 8, r.bottom}, 13, kGold);
      D2D1_RECT_F hr{std::max(r.left, markers_box_.left), std::max(r.top, markers_box_.top), r.right,
                     std::min(r.bottom, markers_box_.bottom)};
      cv_.hit(hr, H_MARKER, (int)std::max<int64_t>(0, m.time_ms - 3000));  // a moment before
    }
    my += 32;
  }
  cv_.pop_clip();
  marker_content_h_ = e->s.markers.size() * 32.f + 12;
}

}  // namespace gl::ui
