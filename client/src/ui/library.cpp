#include "ui/library.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include "gl/match.h"
#include "gl/packs.h"
#include "gl/log.h"
#include "gl/util.h"
#include "../guard.h"
#include "../muxer.h"
#include <thread>

namespace gl::ui {

namespace {
// Does track a already carry everything in track b? Mixing both would play that sound
// twice, a few ms apart (Windows captures each one on its own clock), which sounds hollow.
bool track_contains(const Session& s, int a, int b) {
  if (a == b || a < 0 || b < 0 || a >= (int)s.tracks.size() || b >= (int)s.tracks.size()) return false;
  const std::string& x = s.tracks[a].source;
  const std::string& y = s.tracks[b].source;
  const bool mix_has_mic = s.extra.value("mix_has_mic", false);
  if (x == "mix" && mix_has_mic) return true;
  if (x == "mix" || x == "speakers") return y == "discord" || y == "game" || y == "system" || y == "speakers" || y == "mix";
  if (x == "system") return y == "discord";
  return false;
}
}  // namespace

namespace {

constexpr float kHead = 76, kPad = 28, kGap = 18;
constexpr UINT_PTR TIMER_PLAYHEAD = 1, TIMER_TOAST = 2, TIMER_CREW_ANIM = 3, TIMER_CREW_POLL = 4;
constexpr UINT WM_CLIP_DONE = WM_APP + 50;  // wParam ok, lParam std::wstring* message
constexpr UINT WM_CREW_DATA = WM_APP + 51;  // lParam CrewData*
constexpr UINT WM_CREW_DONE = WM_APP + 52;  // wParam ok, lParam std::wstring* message (nullable)
constexpr UINT WM_LEVELS_DONE = WM_APP + 54;  // track levels measured for an older recording
constexpr UINT WM_CREW_PLAY = WM_APP + 53;  // a download finished that should start playing; lParam std::string* id

enum Hit {
  H_NONE, H_BACK, H_GAME, H_MATCH, H_SETTINGS, H_CREW, H_ROOT, H_PLAY, H_TIMELINE, H_FRAME, H_MARKER,
  H_FOLDER, H_EXTERNAL, H_DELETE, H_REFRESH, H_CLIP_MODE, H_CLIP_IN, H_CLIP_OUT, H_CLIP_SAVE, H_CLIP_CANCEL,
  H_CLIP_PREVIEW, H_TAB, H_HL_SAVE, H_CLIP_PLAY, H_CLIP_SHOW, H_KEEP, H_CREW_DL, H_CREW_WATCH, H_REQ_SEND,
  H_REQ_DECLINE, H_ANGLE, H_ASK_FULL, H_CREW_SETUP, H_AUDIO, H_EXP_MODE, H_EXP_TRACK
};

std::wstring w(const std::string& s) { return widen(s); }

using nlohmann::json;
int64_t ji(const json& j, const char* k) {
  return j.is_object() && j.contains(k) && j[k].is_number() ? (int64_t)std::llround(j[k].get<double>()) : 0;
}
std::string js(const json& j, const char* k) {
  return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
}

uint64_t folder_bytes(const fs::path& p) {
  uint64_t n = 0;
  std::error_code ec;
  for (auto& e : fs::recursive_directory_iterator(p, ec))
    if (e.is_regular_file(ec)) n += e.file_size(ec);
  return n;
}

// Folder ids start with the local start time: 2026-12-20_2114
std::wstring when(const Session& s, bool with_time = true) {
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

std::wstring hours(int64_t ms) {
  const int64_t min = ms / 60000;
  if (min < 60) return std::format(L"{}m", min);
  return std::format(L"{}h {}m", min / 60, min % 60);
}

std::wstring gb(uint64_t b) { return w(format_bytes(b)); }

// Marker colours on the timeline and in the list.
UINT32 marker_color(const Marker& m) {
  if (m.source == MarkerSource::Manual) return kPink;
  const std::string& l = m.label;
  if (l == "Death" || l == "Defeat") return kRed;
  if (l == "Victory") return kGreen;
  if (l == "Assist") return kBlue;
  if (l == "Round won") return kGreen;
  if (l == "Round lost") return kMuted;
  if (l.find("kill") != std::string::npos || l == "Kill" || l == "Pentakill" || l == "First blood" || l == "Ace" ||
      l == "Headshot" || l == "3K" || l == "4K" || l == "MVP")
    return kCyan;
  return kGold;  // objectives
}

std::wstring kda_text(const json& st) {
  return std::format(L"{} / {} / {}", ji(st, "kills"), ji(st, "deaths"), ji(st, "assists"));
}

std::wstring result_text(const json& st) {
  auto r = js(st, "result");
  return r == "Win" ? L"WIN" : r == "Lose" ? L"LOSS" : r == "Tie" ? L"DRAW" : L"";
}

// What a match is called on its card: the champion in League, the map in CS2.
std::wstring headline(const json& st) {
  if (auto c = js(st, "champion"); !c.empty()) return w(c);
  return w(js(st, "map_name"));
}
bool shows_kda(const json& st) { return !headline(st).empty() && st.contains("kills"); }

fs::path thumb_of(const std::wstring& folder, const Session& s) {
  auto t = js(s.extra, "thumb");
  return t.empty() ? fs::path() : fs::path(folder) / widen(t);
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
}

void LibraryWindow::show() {
  if (!hwnd_) return;
  refresh();
  ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
  SetForegroundWindow(hwnd_);
  fetch_crew_async();
  SetTimer(hwnd_, TIMER_CREW_POLL, 60'000, nullptr);
}

void LibraryWindow::set_recordings_dir(const std::wstring& dir) {
  if (dir == root_) return;
  root_ = dir;
  go(Page::Home);
  refresh();
}

void LibraryWindow::stop_playback() {
  if (player_.is_open()) player_.pause();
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
  switch (m) {
    case WM_CREATE: {
      BOOL dark = TRUE;
      DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
      COLORREF cap = RGB(0x0D, 0x0B, 0x1C);
      DwmSetWindowAttribute(hwnd_, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof cap);
      return 0;
    }
    case WM_SIZE:
      cv_.resize(LOWORD(lp), HIWORD(lp));
      if (page_ == Page::Settings) place_settings();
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
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE:
      player_.close();
      ShowWindow(hwnd_, SW_HIDE);  // stays in the tray
      go(Page::Home);
      return 0;
    case WM_TIMER:
      if (wp == TIMER_TOAST) {
        KillTimer(hwnd_, TIMER_TOAST);
        toast_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      if (wp == TIMER_CREW_POLL && IsWindowVisible(hwnd_)) fetch_crew_async();
      if (wp == TIMER_CREW_ANIM) {
        if (downloads_.empty() && answering_.empty()) KillTimer(hwnd_, TIMER_CREW_ANIM);
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      if (wp == TIMER_PLAYHEAD) {
        // In clip mode, preview loops inside the clip.
        if (clip_mode_ && player_.is_open() && player_.playing() && pos_ms() >= clip_out_) player_.pause();
        player_.tick();
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    case WM_LBUTTONDOWN: {
      const auto* h = cv_.hit_at(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
      if (h && (h->id == H_CLIP_IN || h->id == H_CLIP_OUT)) {
        drag_ = h->id == H_CLIP_IN ? 1 : 2;
        SetCapture(hwnd_);
      }
      return 0;
    }
    case WM_CREW_DATA: {
      std::unique_ptr<CrewData> d(reinterpret_cast<CrewData*>(lp));
      crew_loading_ = false;
      if (d && !crew_fixed_) crew_ = std::move(*d);
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_CREW_DONE: {
      std::unique_ptr<std::wstring> msg(reinterpret_cast<std::wstring*>(lp));
      for (auto it = downloads_.begin(); it != downloads_.end();) it = it->second->load() < 0 ? downloads_.erase(it) : std::next(it);
      for (auto it = answering_.begin(); it != answering_.end();) it = it->second->load() < 0 ? answering_.erase(it) : std::next(it);
      if (msg && !msg->empty()) toast(*msg);
      fetch_crew_async();
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_LEVELS_DONE: refresh(); return 0;
    case WM_CREW_PLAY: {
      std::unique_ptr<std::string> id(reinterpret_cast<std::string*>(lp));
      if (id && page_ == Page::Match && *id == angle_id_) play_from(pos_ms());
      return 0;
    }
    case WM_CLIP_DONE: {
      std::unique_ptr<std::wstring> msg(reinterpret_cast<std::wstring*>(lp));
      --exporting_;
      toast(msg ? *msg : std::wstring(wp ? L"Clip saved" : L"Clip failed"));
      refresh();
      return 0;
    }
    case WM_MOUSEMOVE: {
      mouse_x_ = dip(GET_X_LPARAM(lp));
      mouse_y_ = dip(GET_Y_LPARAM(lp));
      if (drag_) {
        const int64_t t = time_at(mouse_x_);
        if (drag_ == 1) clip_in_ = std::clamp<int64_t>(t, 0, clip_out_ - 1000);
        else clip_out_ = std::clamp<int64_t>(t, clip_in_ + 1000, timeline_ms_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        tracking_ = true;
      }
      const auto* h = cv_.hit_at(mouse_x_, mouse_y_);
      int id = h ? h->id : 0, arg = h ? h->arg : 0;
      SetCursor(LoadCursorW(nullptr, id ? IDC_HAND : IDC_ARROW));
      if (id != hover_id_ || arg != hover_arg_ || id == H_TIMELINE) {
        hover_id_ = id;
        hover_arg_ = arg;
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_ = false;
      mouse_x_ = mouse_y_ = -1;
      hover_id_ = hover_arg_ = 0;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, hover_id_ ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_LBUTTONUP:
      if (drag_) {
        drag_ = 0;
        ReleaseCapture();
        if (player_.is_open()) play_from(clip_in_);
        return 0;
      }
      click(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
      return 0;
    case WM_XBUTTONUP:
      if (page_ != Page::Home) go(page_ == Page::Match ? Page::Game : Page::Home);
      return TRUE;
    case WM_MOUSEWHEEL: scroll(-GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 90.f); return 0;
    case WM_KEYDOWN:
      if (page_ == Page::Settings && wp == VK_ESCAPE) close_settings_page();
      else if ((wp == VK_ESCAPE || wp == VK_BACK) && page_ != Page::Home) go(page_ == Page::Match ? Page::Game : Page::Home);
      else if (wp == VK_SPACE && page_ == Page::Match) {
        if (!player_.is_open()) play_from(0);
        else player_.toggle();
      } else if ((wp == VK_LEFT || wp == VK_RIGHT) && player_.is_open())
        play_from(std::max<int64_t>(0, pos_ms() + (wp == VK_LEFT ? -5000 : 5000)));
      else if (wp == VK_F5) refresh();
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
  std::error_code ec;
  for (auto& e : fs::directory_iterator(fs::path(root_), ec)) {
    if (!e.is_directory()) continue;
    auto s = load_session(e.path() / L"session.json");
    if (!s) continue;
    Entry en{e.path().wstring(), *s, folder_bytes(e.path()), json::object()};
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
  place_settings();
}

void LibraryWindow::close_settings_page() {
  if (page_ == Page::Settings) go(before_settings_ == Page::Settings ? Page::Home : before_settings_);
}

void LibraryWindow::place_settings() {
  if (!settings_view_) return;
  if (page_ != Page::Settings) { ShowWindow(settings_view_, SW_HIDE); return; }
  RECT rc;
  GetClientRect(hwnd_, &rc);
  const int top = (int)std::lround(kHead * GetDpiForWindow(hwnd_) / 96.f);
  SetWindowPos(settings_view_, HWND_TOP, 0, top, rc.right, std::max<int>(0, rc.bottom - top), SWP_SHOWWINDOW);
  SetFocus(settings_view_);
}

void LibraryWindow::go(Page p) {
  if (p != Page::Settings && settings_view_) ShowWindow(settings_view_, SW_HIDE);
  if (p != Page::Match) {
    player_.close();
    KillTimer(hwnd_, TIMER_PLAYHEAD);
  }
  if (p == Page::Crew && p != page_) fetch_crew_async();
  angle_id_.clear();
  audio_ = 0;
  page_ = p;
  clip_mode_ = false;
  tab_ = 0;
  scroll_ = 0;
  marker_scroll_ = 0;
  moments_scroll_ = 0;
  moments_user_scrolled_ = false;
  hover_id_ = 0;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::scroll(float dy) {
  if (page_ == Page::Match && inside(moments_box_, mouse_x_, mouse_y_)) {
    const float view = moments_box_.bottom - moments_box_.top;
    moments_scroll_ = std::clamp(moments_scroll_ + dy, 0.f, std::max(0.f, moments_content_h_ - view));
    moments_user_scrolled_ = true;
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
  if (s.recording == status_.recording && s.server == status_.server && s.server_mismatch == status_.server_mismatch)
    return;
  status_ = s;
  if (hwnd_ && IsWindowVisible(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------- actions

void LibraryWindow::click(float x, float y) {
  const auto* h = cv_.hit_at(x, y);
  if (!h) return;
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
    case H_CREW: go(Page::Crew); break;
    case H_CREW_SETUP:
      if (on_server_settings) on_server_settings();
      else if (on_settings) on_settings();
      break;
    case H_CREW_DL: download_video(h->arg, false); break;
    case H_CREW_WATCH:
      if (h->arg >= 0 && h->arg < (int)crew_.videos.size()) {
        const auto& v = crew_.videos[h->arg];
        // In this match too? Watch it in sync with your own recording.
        for (auto& en : entries_)
          if (same_match(en.s.extra.value("match_key", ""), v.match_key)) {
            match_id_ = en.s.id;
            game_id_ = en.s.game_id;
            go(Page::Match);
            angle_id_ = v.id;
            play_from(v.range_start_ms);
            return;
          }
        const fs::path f = crew_cache_file(v.id);
        ShellExecuteW(hwnd_, L"open", f.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      }
      break;
    case H_REQ_SEND: answer_request(h->arg, true); break;
    case H_REQ_DECLINE: answer_request(h->arg, false); break;
    case H_ANGLE: {
      const int64_t at = player_.is_open() ? pos_ms() : 0;
      auto list = angles();
      if (h->arg == 0) {
        angle_id_.clear();
        play_from(at);
      } else if (h->arg - 1 < (int)list.size()) {
        const auto& a = list[h->arg - 1];
        angle_id_ = crew_.videos[a.video].id;
        if (a.cached) play_from(at);
        else download_video(a.video, true);
      }
      break;
    }
    case H_ASK_FULL: ask_full_quality(); break;
    case H_AUDIO: choose_audio(audio_btn_); break;
    case H_EXP_MODE: ensure_export_defaults(); export_mixed_ = h->arg == 0; break;
    case H_EXP_TRACK:
      ensure_export_defaults();
      if (h->arg >= 0 && h->arg < (int)export_sel_.size()) {
        export_sel_[h->arg] = !export_sel_[h->arg];
        if (export_sel_[h->arg]) if (const Entry* e = match()) {
          // Never the same sound twice: picking a track unticks what overlaps it.
          std::wstring dropped;
          for (int j = 0; j < (int)export_sel_.size(); ++j)
            if (j != h->arg && export_sel_[j] && (track_contains(e->s, j, h->arg) || track_contains(e->s, h->arg, j))) {
              export_sel_[j] = false;
              dropped += (dropped.empty() ? L"" : L", ") + w(e->s.tracks[j].name);
            }
          if (!dropped.empty())
            toast(dropped + L" unticked: it shares sound with " + w(e->s.tracks[h->arg].name) + L", and mixing both would echo");
        }
        if (std::none_of(export_sel_.begin(), export_sel_.end(), [](bool b) { return b; })) export_sel_[h->arg] = true;
      }
      break;
    case H_ROOT: ShellExecuteW(hwnd_, L"open", root_.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case H_REFRESH: refresh(); break;
    case H_PLAY:
      if (!player_.is_open()) play_from(0);
      else player_.toggle();
      break;
    case H_TIMELINE: {
      const float f = std::clamp((x - timeline_.left) / std::max(1.f, timeline_.right - timeline_.left), 0.f, 1.f);
      play_from((int64_t)(f * timeline_ms_));
      break;
    }
    case H_FRAME:
    case H_MARKER: moments_user_scrolled_ = false; play_from(h->arg); break;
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
        auto s = load_session(fs::path(e->folder) / L"session.json");
        if (s) {
          s->kept = !s->kept;
          save_session(fs::path(e->folder) / L"session.json", *s);
          toast(s->kept ? L"Kept: this match is never removed or compressed automatically"
                        : L"No longer kept: the storage cap and compression can include it");
          refresh();
        }
      }
      break;
    case H_CLIP_CANCEL: clip_mode_ = false; break;
    case H_CLIP_PREVIEW: play_from(clip_in_); break;
    case H_CLIP_SAVE:
      export_clip(clip_in_, clip_out_, "", -1);
      clip_mode_ = false;
      break;
    case H_TAB: tab_ = h->arg; marker_scroll_ = 0; break;
    case H_HL_SAVE:
      if (auto* e = match(); e && h->arg >= 0 && h->arg < (int)e->s.highlights.size()) {
        const auto& hl = e->s.highlights[h->arg];
        export_clip(hl.start_ms, hl.end_ms, hl.label, h->arg);
      }
      break;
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
  const Entry* e = match();
  if (!e || !player_.is_open()) return 0;
  int64_t pos = player_.position_ms();
  for (auto& a : angles())
    if (player_.file() == crew_cache_file(crew_.videos[a.video].id)) return pos + a.offset_ms;
  for (auto& f : e->s.files)
    if (player_.file().filename() == fs::path(widen(f.name)).filename()) return pos + f.start_ms;
  return pos;
}

void LibraryWindow::play_from(int64_t ms) {
  const Entry* e = match();
  if (!e) return;
  ms = std::max<int64_t>(0, ms);
  fs::path file;
  int64_t start = 0;
  if (!angle_id_.empty()) {
    for (auto& a : angles())
      if (crew_.videos[a.video].id == angle_id_ && a.cached) {
        file = crew_cache_file(angle_id_);
        start = a.offset_ms;
      }
    if (file.empty()) angle_id_.clear();  // not here (yet): back to your own view
  }
  // A session has one file unless the game changed resolution: find the part.
  const MediaFile* part = nullptr;
  for (auto& f : e->s.files)
    if (ms >= f.start_ms || !part) part = &f;
  if (file.empty()) {
    if (!part) return;
    file = fs::path(e->folder) / widen(part->name);
    start = part->start_ms;
  }
  const int want_audio = angle_id_.empty() ? audio_ : 0;  // a friend's copy has one track
  if (!player_.is_open() || player_.file() != file || player_.audio_track() != want_audio) {
    if (!player_.open(hwnd_, file, want_audio)) {
      MessageBoxW(hwnd_, L"Windows couldn't open this video. Try \"Open in your player\".", L"Lobby Tapes",
                  MB_ICONWARNING);
      return;
    }
    SetTimer(hwnd_, TIMER_PLAYHEAD, 200, nullptr);
  }
  place_player();
  player_.seek(std::max<int64_t>(0, ms - start));
  player_.play();
}

void LibraryWindow::place_player() {
  if (!player_.is_open()) return;
  const float s = GetDpiForWindow(hwnd_) / 96.f;
  RECT r{(LONG)std::lround(video_.left * s), (LONG)std::lround(video_.top * s), (LONG)std::lround(video_.right * s),
         (LONG)std::lround(video_.bottom * s)};
  player_.place(r);
}

void LibraryWindow::delete_match() {
  const Entry* e = match();
  if (!e) return;
  auto msg = std::format(L"Delete this {} match from {}?\n\nIt goes to the Recycle Bin ({}), so you can still get it back.",
                         w(e->s.game_name), when(e->s), gb(e->bytes));
  if (MessageBoxW(hwnd_, msg.c_str(), L"Lobby Tapes", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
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

void LibraryWindow::ensure_export_defaults() {
  const Entry* e = match();
  if (!e || export_for_ == e->s.id) return;
  // Older recordings: measure the tracks once, in the background, so silent ones are marked.
  if (!e->s.extra.contains("track_levels") && e->s.state != SessionState::Recording && !e->s.files.empty()) {
    const fs::path folder = e->folder, file = folder / widen(e->s.files.front().name);
    HWND hw = hwnd_;
    std::thread([=] {
      guarded("track levels", [&] {
        auto lv = audio_levels_db(file);
        auto s = load_session(folder / L"session.json");
        if (lv.empty() || !s) return;
        s->extra["track_levels"] = lv;
        std::string line;
        for (size_t i = 0; i < lv.size(); ++i)
          line += std::format("{}{} {:.0f} dB", i ? ", " : "", i < s->tracks.size() ? s->tracks[i].name : "?", lv[i]);
        log_info("track levels of {}: {}", s->id, line);
        save_session(folder / L"session.json", *s);
        PostMessageW(hw, WM_LEVELS_DONE, 0, 0);
      });
    }).detach();
  }
  // Work out, in the background, which track Windows' player calls which (it lists them
  // in its own order), so the first press of play is quick and plays the right sound.
  if (e->s.state != SessionState::Recording) {
    std::vector<fs::path> files;
    for (auto& f : e->s.files) files.push_back(fs::path(e->folder) / widen(f.name));
    std::thread([files] {
      guarded("audio order", [&] {
        for (auto& f : files) if (fs::exists(f)) audio_streams_by_sound(f);
        return true;
      });
    }).detach();
  }
  export_for_ = e->s.id;
  export_sel_.assign(std::max<size_t>(1, e->s.tracks.size()), false);
  export_sel_[0] = true;  // the full mix...
  // ...plus your mic, on recordings made before the full mix included it.
  if (!e->s.extra.value("mix_has_mic", false))
    for (size_t i = 0; i < e->s.tracks.size(); ++i)
      if (e->s.tracks[i].source == "mic") export_sel_[i] = true;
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

void LibraryWindow::start_clip_mode() {
  ensure_export_defaults();
  const Entry* e = match();
  if (!e || e->s.state == SessionState::Recording) return;
  const int64_t dur = e->s.duration_ms();
  int64_t mid = dur / 2;
  if (player_.is_open()) mid = pos_ms();
  else if (!e->s.highlights.empty()) mid = (e->s.highlights[0].start_ms + e->s.highlights[0].end_ms) / 2;
  clip_in_ = std::clamp<int64_t>(mid - 15'000, 0, std::max<int64_t>(0, dur - 1000));
  clip_out_ = std::clamp<int64_t>(mid + 15'000, clip_in_ + 1000, dur);
  clip_mode_ = true;
}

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
  std::string base = label.empty() ? "clip" : label;
  for (auto& c : base) if (!std::isalnum((unsigned char)c)) c = '-';
  std::string at = format_duration(start_ms);
  std::replace(at.begin(), at.end(), ':', '-');  // no colons in Windows file names
  const std::string name = std::format("clips/{}_{}.mp4", base, at);
  // Audio: one mixed track of the chosen tracks, or every track kept separate.
  ensure_export_defaults();
  AudioPlan plan;
  std::string audio_note;
  const int ntracks = std::max<int>(1, (int)e->s.tracks.size());
  if (export_mixed_) {
    std::vector<int> sel;
    for (int i = 0; i < (int)export_sel_.size(); ++i) if (export_sel_[i]) sel.push_back(i);
    // Drop any track another chosen track already carries (it would echo).
    std::erase_if(sel, [&](int i) {
      return std::any_of(sel.begin(), sel.end(), [&](int j) { return track_contains(e->s, j, i) && !(track_contains(e->s, i, j) && i < j); });
    });
    if (sel.size() == 1 && !(mic_mono_ && e->s.tracks[sel[0]].source == "mic")) {
      plan.copy = sel;  // one track as it is: no re-encode
    } else {
      plan.mix = sel;
      plan.mix_title = "Mix";
      if (mic_mono_)
        for (int i : sel) if (e->s.tracks[i].source == "mic") plan.mono.push_back(i);
    }
    for (int i : sel) audio_note += (audio_note.empty() ? "" : " + ") + e->s.tracks[i].name;
  } else {
    for (int i = 0; i < ntracks; ++i) {
      plan.copy.push_back(i);
      plan.copy_titles.push_back(i < (int)e->s.tracks.size() ? e->s.tracks[i].name : "");
    }
    audio_note = "separate tracks";
  }
  ++exporting_;
  toast(L"Saving clip\u2026");
  HWND hw = hwnd_;
  std::thread([=] {
    std::string err;
    bool ok = guarded("clip", [&] {
      std::error_code ec;
      fs::create_directories(folder / L"clips", ec);
      if (!cut_with_audio(src, folder / widen(name), start_ms - off, end_ms - off, plan, &err)) return false;
      auto s = load_session(folder / L"session.json");
      if (!s) return false;
      if (!s->extra.contains("clips") || !s->extra["clips"].is_array()) s->extra["clips"] = nlohmann::json::array();
      auto& list = s->extra["clips"];
      for (size_t i = 0; i < list.size(); ++i)
        if (js(list[i], "file") == name) { list.erase(i); break; }
      list.push_back({{"file", name}, {"start_ms", start_ms}, {"end_ms", end_ms}, {"label", label.empty() ? "Clip" : label}, {"audio", audio_note}});
      if (highlight >= 0 && highlight < (int)s->highlights.size()) s->highlights[highlight].file = name;
      return save_session(folder / L"session.json", *s);
    }, false);
    auto* msg = new std::wstring(ok ? L"Clip saved: " + widen(name.substr(6))
                                    : L"Couldn't save the clip" + (err.empty() ? L"" : L": " + widen(err)));
    if (ok) log_info("clip saved {}", name);
    else log_warn("clip failed: {}", err);
    if (!PostMessageW(hw, WM_CLIP_DONE, ok, reinterpret_cast<LPARAM>(msg))) delete msg;
  }).detach();
}

// ---------------------------------------------------------------- crew

void LibraryWindow::show_crew() {
  show();
  go(Page::Crew);
}

void LibraryWindow::set_crew(const CrewData& d, bool fixed) {
  crew_ = d;
  crew_fixed_ = fixed;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::fetch_crew_async() {
  if (crew_fixed_ || crew_loading_ || !hwnd_) return;
  crew_loading_ = true;
  HWND hw = hwnd_;
  std::thread([hw] {
    auto* d = new CrewData(guarded("crew fetch", [] { return fetch_crew(); }, CrewData{}));
    if (!PostMessageW(hw, WM_CREW_DATA, 0, reinterpret_cast<LPARAM>(d))) delete d;
  }).detach();
}

std::wstring LibraryWindow::game_title(const std::string& id) const {
  if (auto* p = packs::find(id)) return w(p->name);
  for (auto& g : groups_)
    if (g.id == id) return g.name;
  return id.empty() ? L"A game" : w(id);
}

std::vector<LibraryWindow::Angle> LibraryWindow::angles() const {
  std::vector<Angle> out;
  const Entry* e = match();
  if (!e) return out;
  const std::string key = e->s.extra.value("match_key", "");
  const auto mine = parse_utc_iso(e->s.started_utc);
  if (key.empty() || !mine) return out;
  for (int i = 0; i < (int)crew_.videos.size(); ++i) {
    const auto& v = crew_.videos[i];
    if (!same_match(key, v.match_key) || v.owner == crew_.me) continue;
    Angle a;
    a.video = i;
    a.name = w(v.owner) + (v.kind == "full" ? L" \u00b7 full" : L"");
    // CS2: lined up on a moment you both saw in the game, whatever your PC clocks say.
    // League: by when each recording started.
    if (auto shared = shared_moment_offset(key, v.match_key)) {
      a.offset_ms = *shared + v.range_start_ms;
    } else {
      const auto theirs = parse_utc_iso(v.start_utc);
      if (!theirs) continue;
      a.offset_ms = *theirs - *mine + v.range_start_ms;
    }
    std::error_code ec;
    const fs::path f = crew_cache_file(v.id);
    a.cached = fs::exists(f, ec) && (v.bytes <= 0 || (int64_t)fs::file_size(f, ec) == v.bytes);
    out.push_back(a);
  }
  return out;
}

void LibraryWindow::download_video(int i, bool then_play) {
  if (i < 0 || i >= (int)crew_.videos.size()) return;
  const CrewVideo v = crew_.videos[i];
  if (downloads_.count(v.id)) return;
  auto prog = std::make_shared<std::atomic<int>>(0);
  downloads_[v.id] = prog;
  SetTimer(hwnd_, TIMER_CREW_ANIM, 400, nullptr);
  toast(L"Downloading " + w(v.owner) + L"\u2019s video\u2026");
  HWND hw = hwnd_;
  std::thread([=] {
    std::string err;
    const bool ok = guarded("crew download", [&] {
      return download_crew_video(v, nullptr, [&](double p) { prog->store((int)(p * 1000)); }, &err);
    }, false);
    prog->store(-1);
    if (ok) log_info("downloaded {}'s video {}", v.owner, v.id);
    else log_warn("download {} failed: {}", v.id, err);
    if (ok && then_play) {
      auto* id = new std::string(v.id);
      if (!PostMessageW(hw, WM_CREW_PLAY, 0, reinterpret_cast<LPARAM>(id))) delete id;
    }
    auto* msg = new std::wstring(ok ? (then_play ? L"" : widen(v.owner) + L"\u2019s video is ready")
                                    : L"Download stopped: " + widen(err));
    if (!PostMessageW(hw, WM_CREW_DONE, ok, reinterpret_cast<LPARAM>(msg))) delete msg;
  }).detach();
}

void LibraryWindow::answer_request(int i, bool approve) {
  if (i < 0 || i >= (int)crew_.requests.size()) return;
  const CrewRequest r = crew_.requests[i];
  if (answering_.count(r.id)) return;
  auto prog = std::make_shared<std::atomic<int>>(0);
  answering_[r.id] = prog;
  SetTimer(hwnd_, TIMER_CREW_ANIM, 400, nullptr);
  HWND hw = hwnd_;
  const fs::path root = root_;
  std::thread([=] {
    std::string err;
    const bool ok = guarded("crew answer", [&] {
      return answer_full_quality(r, approve, root, nullptr, [&](double p) { prog->store((int)(p * 1000)); }, &err);
    }, false);
    prog->store(-1);
    auto* msg = new std::wstring(!ok ? L"Couldn\u2019t answer: " + widen(err)
                                 : approve ? L"Sent to " + widen(r.requester) : L"Declined " + widen(r.requester) + L"\u2019s request");
    if (!PostMessageW(hw, WM_CREW_DONE, ok, reinterpret_cast<LPARAM>(msg))) delete msg;
  }).detach();
}

void LibraryWindow::ask_full_quality() {
  for (auto& a : angles()) {
    const auto& v = crew_.videos[a.video];
    if (v.id != angle_id_ || v.kind != "multicam") continue;
    const int64_t t = pos_ms() - a.offset_ms;  // their time
    const int64_t from = std::max<int64_t>(0, t - 30'000);
    const int64_t to = std::min<int64_t>(v.duration_ms > 0 ? v.duration_ms : t + 30'000, t + 30'000);
    if (to <= from) return;
    HWND hw = hwnd_;
    toast(std::format(L"Asking {} for {} \u2013 {} in full quality\u2026", w(v.owner), w(format_duration(from)),
                      w(format_duration(to))));
    std::thread([=] {
      std::string err;
      const bool ok = guarded("crew request", [&] { return request_full_quality(v, from, to, &err); }, false);
      auto* msg = new std::wstring(ok ? L"Asked " + widen(v.owner) + L". You\u2019ll see it on the Crew page when they send it."
                                      : L"Couldn\u2019t ask: " + widen(err));
      if (!PostMessageW(hw, WM_CREW_DONE, ok, reinterpret_cast<LPARAM>(msg))) delete msg;
    }).detach();
    return;
  }
}

// ---------------------------------------------------------------- painting

void LibraryWindow::paint() {
  if (!cv_.begin(hwnd_)) return;
  cv_.clear(kNight);
  switch (page_) {
    case Page::Home: paint_home(); break;
    case Page::Game: paint_game(); break;
    case Page::Match: paint_match(); break;
    case Page::Crew: paint_crew(); break;
    case Page::Settings: break;  // the settings view draws itself below the header
  }
  paint_header();  // last: on top of scrolled content
  if (!toast_.empty()) {
    const float tw = cv_.text_width(toast_, 14) + 36, W = cv_.width(), H = cv_.height();
    D2D1_RECT_F r{(W - tw) / 2, H - 64, (W + tw) / 2, H - 24};
    cv_.fill(r, kPanel2, 0.97f, 20);
    cv_.stroke(r, kCyan, 0.5f, 20);
    cv_.text(toast_, r, 14, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  cv_.end();
  if (page_ == Page::Match) place_player();
}

void LibraryWindow::paint_moments(D2D1_RECT_F r, const Entry& e) {
  cv_.fill(r, kPanel, 1, 12);
  const int64_t now = player_.is_open() ? pos_ms() : 0;
  float y = r.top + 14;
  const float x = r.left + 16, rw = r.right - 16;
  cv_.text(L"AT " + w(format_duration(now)), {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 22;
  // Your score so far, counted from the markers up to the playhead.
  int k = 0, d = 0, a = 0, obj = 0;
  for (auto& m : e.s.markers) {
    if (m.time_ms > now) break;
    const UINT32 c = marker_color(m);
    k += c == kCyan;
    d += c == kRed && m.label == "Death";
    a += c == kBlue;
    obj += c == kGold;
  }
  const bool has_kda = !e.stats.empty() || k + d + a > 0;
  if (has_kda) {
    cv_.text(std::format(L"{} / {} / {}", k, d, a), {x, y, rw, y + 34}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
    y += 34;
    cv_.text(std::format(L"kills / deaths / assists \u00b7 {} objective{}", obj, obj == 1 ? L"" : L"s"), {x, y, rw, y + 18}, 12, kMuted);
    y += 26;
  }
  // The next moment, so you know what's coming.
  const Marker* next = nullptr;
  for (auto& m : e.s.markers)
    if (m.time_ms > now) { next = &m; break; }
  if (next) {
    cv_.text(std::format(L"Next: {} in {}", w(next->label), w(format_duration(next->time_ms - now))), {x, y, rw, y + 18}, 12.5f,
             marker_color(*next));
    y += 26;
  }
  cv_.line({r.left + 12, y}, {r.right - 12, y}, 0xFFFFFF, 0.07f);
  y += 8;
  cv_.text(std::format(L"MOMENTS ({})", e.s.markers.size()), {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 24;
  moments_box_ = {r.left, y, r.right, r.bottom - 8};
  if (e.s.markers.empty()) {
    cv_.para(L"No moments yet. Press Ctrl+Alt+M in a game to mark one.", {x, y, rw, y + 60}, 12.5f, kMuted);
    return;
  }
  // Keep the moment you're at in view unless you've scrolled the list yourself.
  const float row = 28, view = moments_box_.bottom - moments_box_.top;
  int cur = -1;
  for (int i = 0; i < (int)e.s.markers.size(); ++i)
    if (e.s.markers[i].time_ms <= now) cur = i;
  moments_content_h_ = e.s.markers.size() * row;
  if (!moments_user_scrolled_) moments_scroll_ = std::clamp(cur * row - view / 3, 0.f, std::max(0.f, moments_content_h_ - view));
  cv_.push_clip(moments_box_);
  float my = y - moments_scroll_;
  for (int i = 0; i < (int)e.s.markers.size(); ++i, my += row) {
    if (my + row < moments_box_.top || my > moments_box_.bottom) continue;
    const auto& m = e.s.markers[i];
    D2D1_RECT_F rr{r.left + 6, my, r.right - 6, my + row - 2};
    const int arg = (int)std::max<int64_t>(0, m.time_ms - 3000);
    const bool hov = hover_id_ == H_MARKER && hover_arg_ == arg;
    if (i == cur) cv_.fill(rr, kPanel2, 1, 6), cv_.fill({rr.left, rr.top + 4, rr.left + 3, rr.bottom - 4}, kCyan, 1, 1);
    else if (hov) cv_.fill(rr, kPanel2, 0.7f, 6);
    const bool past = m.time_ms <= now;
    cv_.text(w(format_duration(m.time_ms)), {rr.left + 10, rr.top, rr.left + 62, rr.bottom}, 12.5f, kMuted);
    cv_.circle({rr.left + 70, (rr.top + rr.bottom) / 2}, 4, marker_color(m), past ? 1.f : 0.6f);
    cv_.text(w(m.label), {rr.left + 82, rr.top, rr.right - 8, rr.bottom}, 13, past ? kText : kMuted);
    cv_.hit({rr.left, std::max(rr.top, moments_box_.top), rr.right, std::min(rr.bottom, moments_box_.bottom)}, H_MARKER, arg);
  }
  cv_.pop_clip();
}

void LibraryWindow::paint_header() {
  const float W = cv_.width();
  cv_.fill({0, 0, W, kHead}, kNight);
  cv_.line({0, kHead - 0.5f}, {W, kHead - 0.5f}, 0xFFFFFF, 0.07f);
  draw_mark(cv_.rt(), {kPad - 6, 12, kPad + 46, 64});
  cv_.text(L"Lobby Tapes", {kPad + 56, 14, kPad + 400, 42}, 21, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(build_, {kPad + 56, 40, kPad + 400, 60}, 12.5f, kMuted);

  // Buttons on the right: Settings, Crew, Recordings folder.
  float x = W - kPad;
  auto pill = [&](const std::wstring& t, int id) {
    const float tw = cv_.text_width(t, 13.5f) + 28;
    D2D1_RECT_F r{x - tw, 22, x, 54};
    const bool hov = hover_id_ == id;
    cv_.fill(r, hov ? kPanel2 : kPanel, 1, 16);
    cv_.stroke(r, 0xFFFFFF, hov ? 0.18f : 0.09f, 16);
    cv_.text(t, r, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(r, id);
    x -= tw + 10;
  };
  pill(page_ == Page::Settings ? L"\u2715  Close settings" : L"\u2699  Settings", H_SETTINGS);
  {
    int asks = 0;
    for (auto& r : crew_.requests) asks += r.for_me && (r.status == "pending" || r.status == "awaiting_owner");
    pill(asks ? std::format(L"Crew  \u2022 {}", asks) : std::wstring(L"Crew"), H_CREW);
  }
  pill(L"Recordings folder", H_ROOT);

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
    draw_mark(cv_.rt(), {W / 2 - 40, y + 40, W / 2 + 40, y + 120}, 0.9f);
    cv_.text(L"No recordings yet", {kPad, y + 138, W - kPad, y + 170}, 20, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.para(L"Start a League of Legends match and Lobby Tapes records it by itself.\nPress Ctrl+Alt+M during a game "
             L"to mark a moment. Your matches show up here when the game closes.",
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
    cv_.fade({r.left, r.top + th * 0.35f, r.right, r.bottom}, kNight, 0, 0.92f);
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
    cv_.text(std::format(L"{} match{} \u00b7 {} played", n, n == 1 ? L"" : L"es", hours(gr.total_ms)),
             {r.left + 20, r.bottom - 52, r.right - 20, r.bottom - 32}, 14, kText, 0.85f);
    cv_.text(L"Last played " + when(entries_[gr.idx.front()].s), {r.left + 20, r.bottom - 32, r.right - 20, r.bottom - 12},
             12.5f, kMuted);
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
  cv_.fill(ban, kPanel, 1, 18);
  if (!cv_.picture(thumb_of(entries_[g->idx.front()].folder, entries_[g->idx.front()].s), ban, 18, 0.55f))
    cv_.hgrad(ban, 0x1C1836, 0x2A1F4F, 1, 18);
  cv_.fade(ban, kNight, 0.1f, 0.9f);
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
  chips.push_back({L"Matches", std::to_wstring(g->idx.size())});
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

  cv_.text(L"Matches", {kPad, y, W - kPad, y + 30}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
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

void LibraryWindow::paint_timeline(D2D1_RECT_F r, const Entry& e) {
  const int64_t dur = std::max<int64_t>(1, e.s.duration_ms());
  timeline_ = r;
  timeline_ms_ = dur;
  auto xat = [&](int64_t ms) { return r.left + (r.right - r.left) * (float)std::clamp<double>((double)ms / dur, 0, 1); };
  const float mid = (r.top + r.bottom) / 2;
  // Track, highlight windows, played part.
  cv_.fill({r.left, mid - 3, r.right, mid + 3}, 0xFFFFFF, 0.1f, 3);
  for (auto& h : e.s.highlights)
    if (h.kept) cv_.fill({xat(h.start_ms), r.top + 4, std::max(xat(h.end_ms), xat(h.start_ms) + 3), r.bottom - 4}, kViolet, 0.28f, 4);
  int64_t pos = -1;
  if (player_.is_open()) {
    pos = pos_ms();
    cv_.hgrad({r.left, mid - 3, xat(pos), mid + 3}, kCyan, kViolet, 1, 3);
  }
  // Markers: deaths low, everything else high, so they don't hide each other.
  const Marker* closest = nullptr;
  float closest_d = 8;
  for (auto& m : e.s.markers) {
    const float x = xat(m.time_ms);
    const bool low = marker_color(m) == kRed;
    const float cy = low ? mid + 9 : mid - 9;
    cv_.line({x, mid}, {x, cy}, marker_color(m), 0.6f, 1.5f);
    cv_.circle({x, cy}, m.weight == "high" ? 5.5f : 4.f, marker_color(m));
    const float dd = std::fabs(mouse_x_ - x);
    if (hover_id_ == H_TIMELINE && dd < closest_d) { closest_d = dd; closest = &m; }
  }
  if (pos >= 0) {
    const float x = xat(pos);
    cv_.line({x, r.top}, {x, r.bottom}, kText, 0.9f, 2);
  }
  cv_.hit(r, H_TIMELINE);
  if (clip_mode_) {
    const float a = xat(clip_in_), b = xat(clip_out_);
    cv_.fill({r.left, r.top, a, r.bottom}, kNight, 0.7f);
    cv_.fill({b, r.top, r.right, r.bottom}, kNight, 0.7f);
    cv_.stroke({a, r.top, b, r.bottom}, kCyan, 0.9f, 4, 2);
    for (int i = 0; i < 2; ++i) {
      const float x = i ? b : a;
      D2D1_RECT_F hd{x - 5, r.top - 6, x + 5, r.bottom + 6};
      const bool hov = hover_id_ == (i ? H_CLIP_OUT : H_CLIP_IN) || drag_ == i + 1;
      cv_.fill(hd, hov ? kText : kCyan, 1, 3);
      cv_.hit({x - 9, r.top - 8, x + 9, r.bottom + 8}, i ? H_CLIP_OUT : H_CLIP_IN);
    }
  }
  // Hover: time under the mouse, and the marker if close.
  if (hover_id_ == H_TIMELINE && mouse_x_ >= r.left) {
    const int64_t t = (int64_t)((mouse_x_ - r.left) / (r.right - r.left) * dur);
    std::wstring tip = closest ? w(format_duration(closest->time_ms)) + L"  " + w(closest->label) : w(format_duration(t));
    const float tw = cv_.text_width(tip, 12.5f) + 18;
    const float tx = std::clamp(mouse_x_ - tw / 2, r.left, r.right - tw);
    D2D1_RECT_F tr{tx, r.top - 30, tx + tw, r.top - 6};
    cv_.fill(tr, kPanel2, 0.97f, 6);
    cv_.stroke(tr, 0xFFFFFF, 0.12f, 6);
    cv_.text(tip, tr, 12.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.line({mouse_x_, r.top + 2}, {mouse_x_, r.bottom - 2}, kText, 0.35f, 1);
  }
}

void LibraryWindow::paint_match() {
  const Entry* e = match();
  const Group* g = group();
  if (!e) return;
  ensure_export_defaults();  // once per match: clip audio defaults, and track levels for older recordings
  e = match();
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
  y += 76;

  // Left column: video, controls + timeline, frames. Right column: stats, markers, actions.
  const float right_w = 340, left_w = W - kPad * 2 - right_w - 24;
  const float frames_h = (left_w - 7 * 8) / 8 * 9 / 16 + 26;
  const auto views = angles();
  const float views_h = views.empty() ? 0.f : 42.f;
  const float vid_h = std::max(160.f, std::min(left_w * 9 / 16, H - y - 22 - 96 - frames_h - 20 - views_h - (clip_mode_ ? 72.f : 0.f)));
  const float vid_w = std::min(left_w, vid_h * 16 / 9);
  video_ = {kPad, y, kPad + vid_w, y + vid_h};
  cv_.fill(video_, 0x000000, 1, 12);
  if (!player_.is_open()) {
    if (!cv_.picture(thumb_of(e->folder, e->s), video_, 12, 0.75f)) cv_.hgrad(video_, 0x1C1836, 0x2A1F4F, 1, 12);
    const D2D1_POINT_2F c{(video_.left + video_.right) / 2, (video_.top + video_.bottom) / 2};
    const bool hov = hover_id_ == H_PLAY;
    cv_.circle(c, hov ? 40.f : 36.f, kNight, 0.8f);
    draw_mark(cv_.rt(), {c.x - 22, c.y - 22, c.x + 26, c.y + 26});
    cv_.hit(video_, H_PLAY);
  }
  // Space beside the video (a wide window with a 16:9 picture): the match as it stands
  // at the playhead, and every moment, clickable.
  moments_box_ = {};
  if (left_w - vid_w >= 230) paint_moments({video_.right + 16, video_.top, kPad + left_w, video_.bottom}, *e);
  y += vid_h + 14;

  // Controls
  D2D1_RECT_F pb{kPad, y, kPad + 40, y + 40};
  cv_.fill(pb, hover_id_ == H_PLAY ? kPanel2 : kPanel, 1, 20);
  if (player_.is_open() && player_.playing()) {
    cv_.fill({pb.left + 14, pb.top + 12, pb.left + 18, pb.bottom - 12}, kText);
    cv_.fill({pb.left + 22, pb.top + 12, pb.left + 26, pb.bottom - 12}, kText);
  } else {
    draw_mark(cv_.rt(), {pb.left + 9, pb.top + 8, pb.left + 33, pb.top + 32});
  }
  cv_.hit(pb, H_PLAY);
  if (player_.is_open()) {
    const int64_t total = e->s.duration_ms();
    const int64_t pos = pos_ms();
    cv_.text(w(format_duration(pos)) + L" / " + w(format_duration(total)), {pb.right + 12, y, pb.right + 150, y + 40}, 13,
             kMuted);
  } else {
    cv_.text(w(format_duration(e->s.duration_ms())), {pb.right + 12, y, pb.right + 150, y + 40}, 13, kMuted);
  }
  paint_timeline({kPad + 170, y + 2, kPad + left_w, y + 38}, *e);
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
  if (clip_mode_) {
    // Clip editor: drag the handles on the timeline.
    float bx = kPad + 170;
    cv_.text(std::format(L"Clip {} \u2013 {}  ({})", w(format_duration(clip_in_)), w(format_duration(clip_out_)),
                         w(format_duration(clip_out_ - clip_in_))),
             {bx, y - 2, kPad + left_w, y + 26}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    // Buttons from the right edge of the left column, so they never run under the stats.
    auto bw = [&](const wchar_t* t) { return cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26; };
    float rx2 = kPad + left_w - bw(L"Cancel");
    small_btn(rx2, y - 2, L"Cancel", H_CLIP_CANCEL);
    rx2 -= bw(L"Save clip") + 8;
    small_btn(rx2, y - 2, L"Save clip", H_CLIP_SAVE, true);
    rx2 -= bw(L"\u25b6 Preview") + 8;
    small_btn(rx2, y - 2, L"\u25b6 Preview", H_CLIP_PREVIEW);
  } else {
    float lx = kPad + 170;
    for (auto [c, t] : std::initializer_list<std::pair<UINT32, const wchar_t*>>{
             {kCyan, L"Kills"}, {kBlue, L"Assists"}, {kRed, L"Deaths"}, {kGold, L"Objectives"}, {kPink, L"Your marks"},
             {kViolet, L"Highlights"}}) {
      if (lx + 14 + cv_.text_width(t, 12) > kPad + left_w - 150) break;  // leave room for "Make a clip"
      cv_.circle({lx + 5, y + 10}, 4.5f, c);
      cv_.text(t, {lx + 14, y, lx + 120, y + 20}, 12, kMuted);
      lx += cv_.text_width(t, 12) + 30;
    }
    if (e->s.state != SessionState::Recording) {
      const float bw = cv_.text_width(L"\u2702  Make a clip", 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      small_btn(kPad + left_w - bw, y - 4, L"\u2702  Make a clip", H_CLIP_MODE);
    }
  }
  y += 34;

  // Clip audio: one mixed track of the tracks you pick, or every track kept separate.
  if (clip_mode_) {
    ensure_export_defaults();
    float ax = kPad;
    cv_.text(L"Clip audio", {ax, y, ax + 90, y + 28}, 13, kMuted);
    ax += 82;
    auto chip = [&](const std::wstring& t, int id, int arg, bool on) {
      const float cw = cv_.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 22;
      if (ax + cw > kPad + left_w) { ax = kPad + 82; y += 34; }  // wrap onto a second line
      D2D1_RECT_F c{ax, y, ax + cw, y + 28};
      const bool hov = hover_id_ == id && hover_arg_ == arg;
      if (on) cv_.hgrad(c, kCyan, kViolet, 1, 14);
      else cv_.fill(c, hov ? kPanel2 : kPanel, 1, 14);
      cv_.stroke(c, 0xFFFFFF, hov ? 0.22f : 0.09f, 14);
      cv_.text(t, c, 12.5f, on ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      cv_.hit(c, id, arg);
      ax += cw + 6;
    };
    chip(L"Mixed together", H_EXP_MODE, 0, export_mixed_);
    chip(L"Separate tracks", H_EXP_MODE, 1, !export_mixed_);
    if (export_mixed_) {
      ax += 10;
      cv_.line({ax - 8, y + 4}, {ax - 8, y + 24}, 0xFFFFFF, 0.12f);
      for (size_t i = 0; i < e->s.tracks.size() && i < export_sel_.size(); ++i) {
        chip((export_sel_[i] ? L"\u2713 " : L"") + w(e->s.tracks[i].name), H_EXP_TRACK, (int)i, export_sel_[i]);
      }
    } else {
      cv_.text(std::format(L"All {} tracks, each on its own (for editing)", e->s.tracks.size()), {ax + 6, y, kPad + left_w, y + 28},
               12.5f, kMuted);
    }
    y += 38;
  }

  // Friends' views of the same match, kept in sync by start time.
  if (!views.empty()) {
    float ax = kPad;
    cv_.text(L"Views", {ax, y, ax + 60, y + 30}, 13, kMuted);
    ax += 52;
    auto chip = [&](const std::wstring& t, int arg, bool active) {
      const float cw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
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
    bool multicam_on = false;
    for (int i = 0; i < (int)views.size(); ++i) {
      const auto& v = crew_.videos[views[i].video];
      std::wstring t = views[i].name;
      if (auto d = downloads_.find(v.id); d != downloads_.end()) t += std::format(L"  {}%", std::max(0, d->second->load()) / 10);
      else if (!views[i].cached) t += L"  \u2193";
      const bool on = v.id == angle_id_ && player_.is_open();
      multicam_on |= on && v.kind == "multicam";
      chip(t, i + 1, on);
    }
    if (multicam_on && !clip_mode_) {
      const std::wstring t = L"Ask for this minute in full quality";
      const float bw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      small_btn(kPad + left_w - bw, y + 1, t, H_ASK_FULL);
    }
    y += views_h;
  }

  // Frames strip
  if (e->s.extra.contains("thumbs") && e->s.extra["thumbs"].is_array()) {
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
  const float card_h = has_stats ? 300 : 170;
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
    row(L"CS", std::format(L"{}  ({:.1f}/min)", ji(st, "cs"), ji(st, "cs") / mins));
    row(L"Vision score", std::to_wstring(ji(st, "wards")));
    row(L"Level", std::to_wstring(ji(st, "level")));
    auto mode = js(st, "mode");
    if (!mode.empty()) row(L"Mode", mode == "CLASSIC" ? L"Summoner's Rift" : mode == "ARAM" ? L"ARAM" : w(mode));
    }
  }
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
  {
    float tx = rx;
    const std::wstring tabs[2] = {std::format(L"Markers ({})", e->s.markers.size()),
                                  std::format(L"Highlights & clips ({})", e->s.highlights.size() + clips.size())};
    for (int t = 0; t < 2; ++t) {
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
  if (tab_ == 1) {
    markers_box_ = {rx, ry, rx + right_w, H - 18};
    cv_.fill(markers_box_, kPanel, 1, 12);
    cv_.push_clip(markers_box_);
    float my = ry + 8 - marker_scroll_;
    auto clip_row = [&](const std::wstring& title, const std::wstring& sub, auto&& buttons) {
      cv_.text(title, {rx + 14, my, rx + right_w - 120, my + 22}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(sub, {rx + 14, my + 22, rx + right_w - 120, my + 40}, 12, kMuted);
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
    if (e->s.highlights.empty() && clips.empty())
      cv_.para(L"No highlights yet. Kills, multikills, objectives and your own marks make highlights. "
               L"Or use \u2702 Make a clip under the timeline.",
               {rx + 16, ry + 14, rx + right_w - 16, ry + 90}, 13, kMuted);
    for (int i = 0; i < (int)e->s.highlights.size(); ++i) {
      const auto& hl = e->s.highlights[i];
      const bool saved = !hl.file.empty() && fs::exists(fs::path(e->folder) / widen(hl.file));
      clip_row(w(hl.label.empty() ? "Highlight" : hl.label),
               w(format_duration(hl.start_ms)) + L" \u2013 " + w(format_duration(hl.end_ms)) + L"  \u00b7  " +
                   w(format_duration(hl.end_ms - hl.start_ms)),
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
                   w(js(c, "file").substr(6)),
               [&](float yy) {
                 float bx = rx + right_w - 14;
                 bx -= row_btn(bx, yy, L"Show", H_CLIP_SHOW, i, false) + 6;
                 row_btn(bx, yy, L"Play", H_CLIP_PLAY, i, false);
               });
    }
    cv_.pop_clip();
    marker_content_h_ = (e->s.highlights.size() + clips.size()) * 50.f + 16;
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

void LibraryWindow::paint_crew() {
  const float W = cv_.width(), H = cv_.height();
  view_h_ = H - kHead;
  float y = kHead + 18 - scroll_;
  cv_.text(L"\u2039  Your games", {kPad, y, kPad + 300, y + 30}, 14, hover_id_ == H_BACK ? kCyan : kMuted);
  cv_.hit({kPad, y, kPad + 140, y + 30}, H_BACK);
  y += 36;
  cv_.text(L"Crew", {kPad, y, W - kPad, y + 40}, 28, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  std::wstring sub = crew_.ok ? std::format(L"{} \u00b7 signed in as {}", w(crew_.group), w(crew_.me))
                              : std::wstring(L"Your friends, their views of your matches, and full-quality requests");
  if (crew_loading_) sub += L" \u00b7 checking\u2026";
  cv_.text(sub, {kPad, y + 40, W - kPad, y + 62}, 14, kMuted);
  y += 82;

  auto button = [&](float right, float yy, const std::wstring& t, int id, int arg, bool accent) {
    const float bw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
    D2D1_RECT_F b{right - bw, yy, right, yy + 30};
    const bool hov = hover_id_ == id && hover_arg_ == arg;
    if (accent) cv_.hgrad(b, kCyan, kViolet, hov ? 1.f : 0.85f, 15);
    else cv_.fill(b, hov ? kPanel2 : kNight, 1, 15);
    cv_.stroke(b, 0xFFFFFF, hov ? 0.22f : 0.1f, 15);
    cv_.text(t, b, 13, accent ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, id, arg);
    return bw;
  };
  auto section = [&](float x, float yy, float wdt, const std::wstring& t) {
    cv_.text(t, {x, yy, x + wdt, yy + 26}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  };

  if (!crew_.ok) {
    D2D1_RECT_F box{kPad, y, W - kPad, y + 230};
    cv_.fill(box, kPanel, 1, 18);
    cv_.stroke(box, 0xFFFFFF, 0.07f, 18);
    draw_mark(cv_.rt(), {W / 2 - 30, y + 28, W / 2 + 30, y + 88}, 0.9f);
    std::wstring msg = crew_loading_ && crew_.error.empty() ? L"Checking Crew Clips\u2026"
                       : crew_.error.empty() ? L"No Crew Clips yet." : w(crew_.error);
    cv_.para(msg, {W / 2 - 330, y + 104, W / 2 + 330, y + 160}, 15, kText, 1, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (!crew_loading_) {
      const std::wstring t = L"Open Crew Clips settings";
      const float bw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
      button(W / 2 + bw / 2, y + 170, t, H_CREW_SETUP, 0, true);
    }
    content_h_ = 0;
    return;
  }

  const float right_w = 380, left_w = W - 2 * kPad - right_w - 24, rx = W - kPad - right_w;
  float ry = y, ly = y;

  // ---- right: weekly upload meter
  {
    D2D1_RECT_F c{rx, ry, rx + right_w, ry + 104};
    cv_.fill(c, kPanel, 1, 14);
    cv_.text(L"Your multi-cam uploads this week", {c.left + 18, c.top + 14, c.right - 18, c.top + 36}, 14, kText, 1,
             DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const float frac = crew_.cap_bytes > 0 ? std::min(1.f, (float)crew_.used_bytes / (float)crew_.cap_bytes) : 0;
    D2D1_RECT_F bar{c.left + 18, c.top + 46, c.right - 18, c.top + 56};
    cv_.fill(bar, 0xFFFFFF, 0.08f, 5);
    if (frac > 0)
      cv_.hgrad({bar.left, bar.top, bar.left + (bar.right - bar.left) * frac, bar.bottom}, kCyan, frac > 0.8f ? kGold : kViolet, 1, 5);
    cv_.text(std::format(L"{} of {}", gb((uint64_t)crew_.used_bytes), gb((uint64_t)crew_.cap_bytes)),
             {c.left + 18, c.top + 64, c.right - 18, c.top + 84}, 13, kText);
    cv_.text(L"Oldest copies make room automatically", {c.left + 18, c.top + 80, c.right - 18, c.top + 98}, 12, kMuted);
    ry += 104 + 22;
  }

  // ---- right: friends
  section(rx, ry, right_w, std::format(L"Friends ({})", crew_.members.size()));
  ry += 32;
  {
    const float h = std::max<float>(1, (float)crew_.members.size()) * 46 + 12;
    D2D1_RECT_F c{rx, ry, rx + right_w, ry + h};
    cv_.fill(c, kPanel, 1, 14);
    float my = ry + 6;
    for (auto& m : crew_.members) {
      UINT32 col = kMuted;
      std::wstring st = L"Offline";
      if (m.state == "in_game") { col = kGreen; st = L"In a game \u00b7 " + game_title(m.game_id); }
      else if (m.state == "queue") { col = kGold; st = L"In queue"; }
      else if (m.state == "idle") { col = kCyan; st = L"Online"; }
      cv_.circle({rx + 26, my + 23}, 5, col);
      cv_.text(w(m.name) + (m.name == crew_.me ? L"  (you)" : L"") + (m.role == "owner" ? L"  \u2605" : L""),
               {rx + 42, my + 4, rx + right_w - 16, my + 24}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(st + (m.build_ok ? L"" : L" \u00b7 on another build"), {rx + 42, my + 24, rx + right_w - 16, my + 42}, 12.5f,
               m.build_ok ? kMuted : kGold);
      my += 46;
    }
    if (crew_.members.empty()) cv_.text(L"Nobody else yet", {rx + 18, my, rx + right_w, my + 30}, 13, kMuted);
    ry += h + 22;
  }

  // ---- right: full-quality requests
  section(rx, ry, right_w, L"Full-quality requests");
  ry += 32;
  {
    std::vector<int> shown;
    for (int i = 0; i < (int)crew_.requests.size() && shown.size() < 12; ++i)
      if (crew_.requests[i].for_me || crew_.requests[i].requester == crew_.me) shown.push_back(i);
    const float h = std::max<float>(1, (float)shown.size()) * 74 + 12;
    D2D1_RECT_F c{rx, ry, rx + right_w, ry + h};
    cv_.fill(c, kPanel, 1, 14);
    float my = ry + 8;
    if (shown.empty())
      cv_.para(L"None yet. Watching a friend\u2019s view of a match, ask for a minute in full quality.",
               {rx + 18, my + 4, rx + right_w - 18, my + 60}, 13, kMuted);
    for (int i : shown) {
      const auto& r = crew_.requests[i];
      const std::wstring range = std::format(L"{} \u2013 {}", w(format_duration(r.range_start_ms)), w(format_duration(r.range_end_ms)));
      std::wstring title, line;
      UINT32 col = kMuted;
      if (r.for_me) {
        title = w(r.requester) + L" asks for " + range;
        line = std::format(L"From your recording \u00b7 about {}", gb((uint64_t)r.est_bytes));
      } else {
        title = L"You asked " + w(r.owner) + L" for " + range;
        line = L"Waiting for " + w(r.owner);
      }
      if (r.status == "uploading") line = w(r.owner) + L" is sending it";
      if (r.status == "awaiting_owner") line = r.for_me ? L"Uploaded \u2014 send to finish" : w(r.owner) + L" is sending it";
      if (r.status == "approved") { line = r.for_me ? L"Sent" : L"Ready to download"; col = kGreen; }
      if (r.status == "declined") { line = r.for_me ? L"You declined" : w(r.owner) + L" said no"; col = kRed; }
      cv_.text(title, {rx + 18, my, rx + right_w - 18, my + 22}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(line, {rx + 18, my + 22, rx + right_w - 18, my + 40}, 12.5f, col);
      float bx = rx + right_w - 16;
      if (auto it = answering_.find(r.id); it != answering_.end()) {
        const int pm = std::max(0, it->second->load());
        cv_.text(std::format(L"Sending {}%", pm / 10), {rx + 18, my + 40, bx, my + 66}, 12.5f, kCyan, 1,
                 DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
      } else if (r.for_me && (r.status == "pending" || r.status == "awaiting_owner" || r.status == "uploading")) {
        bx -= button(bx, my + 38, L"Decline", H_REQ_DECLINE, i, false) + 8;
        button(bx, my + 38, L"Send", H_REQ_SEND, i, true);
      } else if (!r.for_me && r.status == "approved") {
        for (int v = 0; v < (int)crew_.videos.size(); ++v) {
          if (crew_.videos[v].id != r.upload_id) continue;
          std::error_code ec;
          if (auto d = downloads_.find(r.upload_id); d != downloads_.end())
            cv_.text(std::format(L"{}%", std::max(0, d->second->load()) / 10), {rx + 18, my + 40, bx, my + 66}, 12.5f, kCyan, 1,
                     DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
          else if (fs::exists(crew_cache_file(r.upload_id), ec)) button(bx, my + 38, L"\u25b6 Watch", H_CREW_WATCH, v, true);
          else button(bx, my + 38, L"Download", H_CREW_DL, v, true);
        }
      }
      my += 74;
    }
    ry += h + 22;
  }

  // ---- left: friends' videos
  section(kPad, ly, left_w, L"Friends\u2019 views");
  ly += 32;
  std::vector<int> vids;
  for (int i = 0; i < (int)crew_.videos.size(); ++i)
    if (crew_.videos[i].owner != crew_.me) vids.push_back(i);
  if (vids.empty()) {
    D2D1_RECT_F c{kPad, ly, kPad + left_w, ly + 110};
    cv_.fill(c, kPanel, 1, 14);
    cv_.para(L"When friends finish a game, a 720p copy of their view lands here (it uploads while they\u2019re not playing). "
             L"If you played the same match, open it and switch views under the timeline.",
             {c.left + 20, c.top + 18, c.right - 20, c.bottom - 10}, 13.5f, kMuted);
    ly += 110;
  }
  for (int i : vids) {
    const auto& v = crew_.videos[i];
    D2D1_RECT_F c{kPad, ly, kPad + left_w, ly + 84};
    cv_.fill(c, kPanel, 1, 14);
    D2D1_RECT_F badge{c.left + 12, c.top + 12, c.left + 12 + 107, c.bottom - 12};
    cv_.hgrad(badge, v.kind == "full" ? kGold : kCyan, kViolet, 0.85f, 8);
    cv_.text(w(v.owner.substr(0, 1)), badge, 26, kNight, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    Session tmp;
    tmp.id = v.session_id;
    tmp.started_utc = v.start_utc;
    bool shared = false;
    for (auto& en : entries_) shared |= same_match(en.s.extra.value("match_key", ""), v.match_key);
    const float tx = badge.right + 16;
    cv_.text(w(v.owner) + L" \u00b7 " + game_title(v.game_id), {tx, c.top + 12, c.right - 200, c.top + 36}, 15, kText, 1,
             DWRITE_FONT_WEIGHT_SEMI_BOLD);
    std::wstring line = when(tmp) + L" \u00b7 " + w(format_duration(v.duration_ms)) + L" \u00b7 " + gb((uint64_t)v.bytes);
    line += v.kind == "full" ? std::format(L" \u00b7 full quality {}\u2013{}", w(format_duration(v.range_start_ms)),
                                           w(format_duration(v.range_end_ms)))
                             : std::wstring(L" \u00b7 720p multi-cam");
    cv_.text(line, {tx, c.top + 36, c.right - 200, c.top + 56}, 12.5f, kMuted);
    if (shared) cv_.text(L"You were in this match too", {tx, c.top + 56, c.right - 200, c.top + 74}, 12.5f, kCyan);
    std::error_code ec;
    const fs::path f = crew_cache_file(v.id);
    const bool cached = fs::exists(f, ec) && (v.bytes <= 0 || (int64_t)fs::file_size(f, ec) == v.bytes);
    if (auto d = downloads_.find(v.id); d != downloads_.end()) {
      const float pf = std::max(0, d->second->load()) / 1000.f;
      D2D1_RECT_F bar{c.right - 180, c.top + 40, c.right - 18, c.top + 46};
      cv_.fill(bar, 0xFFFFFF, 0.08f, 3);
      cv_.hgrad({bar.left, bar.top, bar.left + (bar.right - bar.left) * pf, bar.bottom}, kCyan, kViolet, 1, 3);
      cv_.text(std::format(L"Downloading {}%", (int)(pf * 100)), {c.right - 180, c.top + 16, c.right - 18, c.top + 36}, 12.5f,
               kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    } else if (cached) {
      button(c.right - 18, c.top + 27, shared ? L"\u25b6 Watch in sync" : L"\u25b6 Watch", H_CREW_WATCH, i, true);
    } else {
      button(c.right - 18, c.top + 27, L"Download", H_CREW_DL, i, false);
    }
    ly += 84 + 10;
  }
  content_h_ = std::max(ly, ry) + scroll_ - kHead + 20;
}

}  // namespace gl::ui
