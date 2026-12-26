#include "ui/ambience.h"
#include "ui/setup.h"
#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include "gl/invite.h"
#include "gl/log.h"
#include "guard.h"
#include "paths.h"
#include "ui/svg_path.h"

namespace gl::ui {
// Drawn once, for the clip screens (match_clip.cpp).
extern const char* const kIconSpeaker;
extern const char* const kIconSound;
extern const char* const kIconSilent;
void icon(Canvas& c, const char* d, float x, float y, float size, UINT32 col, float a, bool filled, float width);
namespace {

constexpr UINT WM_FRAME = WM_APP + 1;
constexpr double kRise = 1.05;     // a page starts to appear this long before the walk ends
constexpr UINT32 kWhite = 0xF1EFF8, kSoft = 0xCFCCDD, kQuiet = 0xA9A6BA, kInk = 0x0B0D14;
constexpr double kDissolve = 1.25;
constexpr bool kThemes = false;    // the app can't change its look yet (TODO 6.3): until it can, the setup doesn't ask about it

enum Id {
  B_NONE, B_REC, B_CUSTOM, B_YES, B_NO, B_STOP, B_USE, B_CHANGE, B_NEXT, B_MAIN_DIR, B_ARCH_DIR, B_LATER, B_BACK, B_SHARE,
  S_MAIN = 50, S_ARCH, S_VOLUME, B_MUTE, F_INVITE = 60, F_CREW, F_NAME, F_PASS,
  P_QUALITY = 100, P_SHRINK = 110, P_LOOK = 120,           // steppers: +0 left, +1 right
  C_QUALITY = 200, C_SHRINK = 220, C_LOOK = 240,           // choices: + which
};

double ss(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3 - 2 * x); }
double out3(double x) { x = std::clamp(x, 0.0, 1.0); return 1 - (1 - x) * (1 - x) * (1 - x); }

struct Shrink { const char* id; const wchar_t* name; const wchar_t* note; };
constexpr Shrink kShrinks[] = {
    {"", L"Off", L"Old recordings stay as they are"},
    {"hevc", L"H.265", L"About half the size, plays nearly everywhere"},
    {"av1", L"AV1", L"About a third of the size"},
    {"vvc", L"H.266", L"The smallest files, but slow to make"},
};

// C:\Users\nova\Videos\X -> Videos\X
std::wstring short_path(const std::wstring& p) {
  wchar_t home[MAX_PATH] = {};
  GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
  const std::wstring h = std::wstring(home) + L"\\";
  return h.size() > 1 && p.size() > h.size() && _wcsnicmp(p.c_str(), h.c_str(), h.size()) == 0 ? p.substr(h.size()) : p;
}

std::wstring w_root(const std::wstring& p) { return widen(root_of(narrow(p))); }

double free_gb(const std::wstring& path) {
  fs::path p = path;
  ULARGE_INTEGER a{}, t{}, f{};
  for (int i = 0; i < 12 && !p.empty(); ++i) {  // the folder may not be there yet
    if (GetDiskFreeSpaceExW(p.c_str(), &a, &t, &f)) return a.QuadPart / 1e9;
    if (p == p.parent_path()) break;
    p = p.parent_path();
  }
  return 0;
}

std::vector<DriveInfo> list_drives() {
  std::vector<DriveInfo> out;
  const DWORD mask = GetLogicalDrives();
  for (int i = 0; i < 26; ++i) {
    if (!(mask & (1u << i))) continue;
    const std::wstring root{(wchar_t)(L'A' + i), L':', L'\\'};
    if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
    ULARGE_INTEGER a{}, t{}, f{};
    if (!GetDiskFreeSpaceExW(root.c_str(), &a, &t, &f)) continue;
    out.push_back({narrow(root), a.QuadPart / 1e9, t.QuadPart / 1e9, true});
  }
  return out;
}

double folder_gb(const fs::path& p) {
  std::error_code ec;
  uint64_t n = 0;
  int files = 0;
  for (fs::recursive_directory_iterator it(p, ec), end; !ec && it != end && files < 20000; it.increment(ec), ++files)
    if (it->is_regular_file(ec)) n += it->file_size(ec);
  return n / 1e9;
}

// Can we write there? Makes the folder if it isn't there.
bool usable(const std::wstring& dir) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return false;
  const fs::path t = fs::path(dir) / L"lobbytapes-write-test.tmp";
  { std::ofstream f(t, std::ios::binary); if (!f || !(f << "x")) return false; }
  fs::remove(t, ec);
  return true;
}

bool same_or_inside(const std::wstring& a, const std::wstring& b) {  // is a in b, or b?
  auto tidy = [](std::wstring s) {
    std::replace(s.begin(), s.end(), L'/', L'\\');
    while (!s.empty() && s.back() == L'\\') s.pop_back();
    CharLowerBuffW(s.data(), (DWORD)s.size());
    return s + L"\\";
  };
  return tidy(a).starts_with(tidy(b));
}

bool windows_moves() {
  BOOL on = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
  return on;
}

constexpr UINT32 kFaces[] = {0x67E8F9, 0xC4B5FD, 0xFDBA74, 0x86EFAC, 0xF9A8D4, 0xFDE68A};

std::wstring first_letter(const std::string& name) {
  std::wstring w = widen(name);
  if (w.empty()) return L"?";
  const size_t n = IS_HIGH_SURROGATE(w[0]) && w.size() > 1 ? 2 : 1;
  std::wstring c = w.substr(0, n);
  if (n == 1) CharUpperBuffW(c.data(), 1);
  return c;
}

}  // namespace

// ---------------------------------------------------------------- window

SetupWindow::~SetupWindow() { stop_stage(); }

double SetupWindow::now() const {
  static const LARGE_INTEGER f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart / (double)f.QuadPart;
}

void SetupWindow::create(HINSTANCE inst, const std::wstring& title, const fs::path& media) {
  inst_ = inst;
  media_ = media;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesSetupWindow";
  wc.hCursor = nullptr;
  wc.hbrBackground = nullptr;
  wc.hIcon = make_app_icon(32);
  wc.hIconSm = make_app_icon(16);
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, nullptr, nullptr,
                          inst, this);
  const BOOL dark = TRUE;
  if (hwnd_) DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
  // Variable is Windows 11's own version of the same letters, with the in-between weights.
  ComPtr<IDWriteFontCollection> fonts;
  UINT32 at = 0;
  BOOL there = FALSE;
  if (SUCCEEDED(dwrite()->GetSystemFontCollection(&fonts)) && SUCCEEDED(fonts->FindFamilyName(L"Segoe UI Variable Display", &at, &there)) && there)
    cv_.set_family(L"Segoe UI Variable Display");
}

bool SetupWindow::start_stage() {
  if (stage_.ok()) return true;
  if (!stage_.create(hwnd_)) return false;
  walks_.clear();
  if (auto t = read_file(media_ / L"setup-walk.json"))
    guarded("setup-walk.json", [&] {
      const auto j = nlohmann::json::parse(*t);
      for (auto& [name, v] : j.at("walks").items()) {
        Walk k;
        for (auto& m : v.at("leaving")) k.leaving.push_back(m.get<std::array<float, 9>>());
        for (auto& m : v.at("coming")) k.coming.push_back(m.get<std::array<float, 9>>());
        k.from = v.at("coming_from").get<int>();
        walks_[name] = std::move(k);
      }
    });
  film_.open(&stage_, media_);
  // Without a real graphics card, or with moving pictures switched off in Windows, it stands still.
  still_ = stage_.gpu()->vendor_id == 0x1414 || !windows_moves();
  if (GetEnvironmentVariableW(L"LOBBYTAPES_FILM", nullptr, 0) > 0) still_ = false;  // tests
  film_.set_still(still_);
  film_on_ = film_.has("intro") && film_.has("logo");
  layer_ = stage_.layer();
  old_layer_ = stage_.layer();
  return true;
}

void SetupWindow::stop_stage() {
  tick_on_ = false;
  if (ticks_.joinable()) ticks_.join();
  tick_waiting_ = false;
  sound_.stop();
  film_.close();
  cv_.forget();
  layer_.Reset();
  old_layer_.Reset();
  shades_.clear();
  stage_.destroy();
}

void SetupWindow::show(const Config& cfg) {
  if (!hwnd_) return;
  if (open()) {
    SetForegroundWindow(hwnd_);
    return;
  }
  cfg_ = cfg;
  finished_ = custom_ = tested_ = joined_ = invite_ok_ = busy_ = arch_touched_ = cap_touched_ = false;
  note_.clear();
  error_.clear();
  boxes_.clear();
  hot_.clear();
  walk_.clear();
  old_from_ = leaving_ = dissolve_ = found_from_ = -1;
  taken_ = 0;
  SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & ~WS_EX_LAYERED);
  put_in_middle(hwnd_, 1280, 800);
  ShowWindow(hwnd_, SW_SHOW);
  if (!start_stage()) {  // no way to draw: the Library with safe settings
    log_warn("first setup: skipped, it can't be shown on this PC");
    finish(false);
    return;
  }
  SetForegroundWindow(hwnd_);
  for (const char* s : {"forest", "forest-in", "fire"}) sound_.add(s, media_ / widen(std::format("setup-{}.m4a", s)), true);
  for (const char* s : {"intro", "leg1", "leg2", "leg3", "leg4", "leg5", "leg6", "leg7", "leg8", "up", "found", "main", "tap", "tick"})
    sound_.add(s, media_ / widen(std::format("setup-{}.m4a", s)));
  sound_.start();
  use_volume();
  sound_.set_audible(active_ && !in_game_);
  opened_ = last_ = now();
  page_ = Page::Welcome;
  page_from_ = opened_;
  page_fade_ = 0;
  dirty_ = moved_ = true;
  if (film_on_) film_.walk("intro", "logo", 0);
  prepare_ahead();
  sound_.play("intro");
  sound_.loop("forest", 1.f, 1.5);
  tick_on_ = true;
  ticks_ = std::thread([this] {
    guarded("setup pictures", [this] {
      while (tick_on_) {
        LARGE_INTEGER a, b, f;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        const HRESULT hr = DwmFlush();  // once for every picture the screen shows
        QueryPerformanceCounter(&b);
        if (FAILED(hr) || (b.QuadPart - a.QuadPart) * 1000 < f.QuadPart * 2) Sleep(8);
        if (!tick_waiting_.exchange(true) && !PostMessageW(hwnd_, WM_FRAME, 0, 0)) tick_waiting_ = false;
      }
    });
  });
}

void SetupWindow::set_in_game(bool on) {
  in_game_ = on;
  sound_.set_audible(active_ && !on);
}

LRESULT CALLBACK SetupWindow::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<SetupWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<SetupWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (self) return guarded("first setup", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
  return DefWindowProcW(h, m, wp, lp);
}

LRESULT SetupWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
  auto here = [&](LPARAM l) {  // a point in the window, in the page's own numbers
    const float k = std::max(0.1f, stage_.scale());
    return D2D1_POINT_2F{(GET_X_LPARAM(l) / k - at_.x) / at_.s, (GET_Y_LPARAM(l) / k - at_.y) / at_.s};
  };
  auto on_window = [&](LPARAM l) {
    const float k = std::max(0.1f, stage_.scale());
    return D2D1_POINT_2F{GET_X_LPARAM(l) / k, GET_Y_LPARAM(l) / k};
  };
  double loud = 0;  // where on the volume's line the mouse is
  // Nothing can be pressed until the page is there.
  auto live = [&] { return !finished_ && dissolve_ < 0 && walk_.empty() && page_from_ >= 0 && now() >= page_from_ + (page_ == Page::Welcome ? 3.2 : 0.1); };
  switch (m) {
    case WM_FRAME:
      tick_waiting_ = false;
      frame();
      return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
      ValidateRect(hwnd_, nullptr);
      if (stage_.ok()) { moved_ = true; frame(); }
      return 0;
    case WM_SIZE:
    case WM_DPICHANGED:
      if (m == WM_DPICHANGED) {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      }
      if (stage_.ok() && wp != SIZE_MINIMIZED && stage_.resize()) {
        cv_.forget();
        over_.forget();
        layer_ = stage_.layer();
        old_layer_ = stage_.layer();
        old_from_ = -1;
        dirty_ = moved_ = true;
        frame();
      }
      return 0;
    case WM_GETMINMAXINFO: {
      const float k = GetDpiForWindow(hwnd_) / 96.f;
      auto* i = reinterpret_cast<MINMAXINFO*>(lp);
      i->ptMinTrackSize = {(LONG)(900 * k), (LONG)(620 * k)};
      return 0;
    }
    case WM_ACTIVATE:
      active_ = LOWORD(wp) != WA_INACTIVE;
      sound_.set_audible((active_ || dissolve_ >= 0) && !in_game_);
      caret_from_ = now();
      dirty_ = true;
      return 0;
    case WM_MOUSEMOVE: {
      if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd_, 0};
        tracking_ = TrackMouseEvent(&t);
      }
      const auto p = here(lp);
      const int vol = volume_at(on_window(lp), &loud);
      if (drag_ == S_VOLUME) set_loud((int)std::lround(loud * 100));
      else if (drag_ == S_MAIN || drag_ == S_ARCH) {
        const double pos = (p.x - 302) / 676.0;
        const double other = one_drive_ ? (drag_ == S_MAIN ? cfg_.archive_cap_gb : cfg_.storage_cap_gb) : 0;
        const double most = std::max(5.0, (drag_ == S_MAIN ? main_free_ : arch_free_) - other);
        const double all = drag_ == S_MAIN ? main_free_ : arch_free_;
        const int gb = std::min(slider_gb(pos, all), (int)most);
        (drag_ == S_MAIN ? cfg_.storage_cap_gb : cfg_.archive_cap_gb) = std::max(5, gb);
        cap_touched_ = true;
        dirty_ = true;
      } else if (drag_) {
        boxes_[drag_].mouse_drag(p.x);
        dirty_ = true;
      }
      const auto* h = live() ? cv_.hit_at(p.x, p.y) : nullptr;
      const int id = drag_ == S_VOLUME ? S_VOLUME : vol ? vol : h ? h->id : 0;
      if (id != hover_) {
        hover_ = id;
        if (id && !(id >= F_INVITE && id <= F_PASS)) sound_.play("tick", 0.8f);
        dirty_ = true;
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_ = false;
      if (hover_) { hover_ = 0; dirty_ = true; }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) != HTCLIENT) break;
      SetCursor(LoadCursorW(nullptr, hover_ >= F_INVITE && hover_ <= F_PASS ? IDC_IBEAM : hover_ ? IDC_HAND : IDC_ARROW));
      return TRUE;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
      by_keys_ = false;
      const auto p = here(lp);
      const auto* h = live() ? cv_.hit_at(p.x, p.y) : nullptr;
      down_ = h ? h->id : 0;
      dirty_ = true;
      if (const int vol = finished_ || dissolve_ >= 0 ? 0 : volume_at(on_window(lp), &loud)) {  // also on the way to another page
        down_ = 0;
        SetCapture(hwnd_);
        if (vol == B_MUTE) press(B_MUTE);
        else { drag_ = S_VOLUME; set_loud((int)std::lround(loud * 100)); }
        return 0;
      }
      if (!down_) {
        if (!walk_.empty() && film_.walk_time() > 1.0 && page_ != Page::Welcome && leaving_ < 0) film_.finish_walk(0.35);  // in a hurry
        return 0;
      }
      SetCapture(hwnd_);
      if (down_ >= F_INVITE && down_ <= F_PASS) {
        focus_ = down_;
        caret_from_ = now();
        if (m == WM_LBUTTONDBLCLK) boxes_[down_].double_click();
        else { boxes_[down_].mouse_down(p.x, GetKeyState(VK_SHIFT) < 0); drag_ = down_; }
      } else if (down_ == S_MAIN || down_ == S_ARCH) {
        drag_ = down_;
        tap();
        handle(WM_MOUSEMOVE, wp, lp);
      } else {
        tap();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (GetCapture() == hwnd_) ReleaseCapture();
      const auto p = here(lp);
      const auto* h = cv_.hit_at(p.x, p.y);
      const int was = std::exchange(down_, 0);
      const bool dragged = drag_ != 0;
      if (drag_ == S_VOLUME) tap();  // so you hear how loud it is now
      drag_ = 0;
      dirty_ = true;
      if (was && !dragged && h && h->id == was && live()) press(was);
      return 0;
    }
    case WM_KEYDOWN: {
      if (!live()) {
        if ((wp == VK_ESCAPE || wp == VK_SPACE || wp == VK_RETURN) && !walk_.empty() && leaving_ < 0 && dissolve_ < 0 && page_ != Page::Welcome)
          film_.finish_walk(0.35);
        return 0;
      }
      dirty_ = true;
      caret_from_ = now();
      if (wp == VK_TAB) {
        by_keys_ = true;
        if (order_.empty()) return 0;
        const auto it = std::find(order_.begin(), order_.end(), focus_);
        const int n = (int)order_.size(), i = it == order_.end() ? -1 : (int)(it - order_.begin());
        const bool backwards = GetKeyState(VK_SHIFT) < 0;
        focus_ = order_[i < 0 ? (backwards ? n - 1 : 0) : (i + (backwards ? n - 1 : 1)) % n];
        if (boxes_.count(focus_)) boxes_[focus_].select_all();
        sound_.play("tick", 0.8f);
        return 0;
      }
      if (wp == VK_ESCAPE) { tap(); go_back(); return 0; }
      if (wp == VK_RETURN) {
        if (by_keys_ && focus_ && !boxes_.count(focus_)) { tap(); press(focus_); }
        else primary();
        return 0;
      }
      if (boxes_.count(focus_)) {
        bool changed = false;
        boxes_[focus_].key(hwnd_, wp, &changed);
        if (changed) {
          error_.clear();
          bad_field_ = 0;
          if (focus_ == F_INVITE) check_invite();
          if (focus_ == F_NAME) taken_ = 0;
        }
        return 0;
      }
      if (focus_ == S_VOLUME) {
        const int dir = wp == VK_RIGHT || wp == VK_UP ? 1 : wp == VK_LEFT || wp == VK_DOWN ? -1 : 0;
        if (dir) set_loud(cfg_.sound_volume + 10 * dir), tap();
        return 0;
      }
      if (focus_ == S_MAIN || focus_ == S_ARCH) {
        const int dir = wp == VK_RIGHT || wp == VK_UP ? 1 : wp == VK_LEFT || wp == VK_DOWN ? -1 : 0;
        if (dir) {
          int& gb = focus_ == S_MAIN ? cfg_.storage_cap_gb : cfg_.archive_cap_gb;
          gb = std::max(5, gb + dir * (gb < 100 ? 5 : gb < 500 ? 10 : 50));
          cap_touched_ = true;
          clamp_space();
        }
        return 0;
      }
      if (wp == VK_SPACE && by_keys_ && focus_) { tap(); press(focus_); }
      return 0;
    }
    case WM_CHAR:
      if (live() && boxes_.count(focus_)) {
        bool changed = false;
        boxes_[focus_].character((wchar_t)wp, &changed);
        if (changed) {
          error_.clear();
          bad_field_ = 0;
          if (focus_ == F_INVITE) check_invite();
          if (focus_ == F_NAME) taken_ = 0;
          caret_from_ = now();
          dirty_ = true;
        }
      }
      return 0;
    case WM_CLOSE:
      close_now();
      return 0;
    default: break;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

void SetupWindow::tap() { sound_.play("tap", 1.f); }

// ---------------------------------------------------------------- from page to page

int SetupWindow::stop_of(Page p) const {
  switch (p) {
    case Page::Welcome: return 0;
    case Page::Ask: case Page::Run: case Page::Quality: return 1;
    case Page::Result: case Page::Change: case Page::Old: return 2;
    case Page::Folders: return 3;
    case Page::Space: return 4;
    case Page::Start: return 5;
    case Page::Crew: return 6;
    case Page::Invite: case Page::Account: return 7;
    case Page::In: return 8;
  }
  return 0;
}

void SetupWindow::prepare_ahead() {
  if (!film_on_) return;
  // The next walk and where it ends, so pressing a button starts it at once.
  const int s = stop_of(page_);
  std::vector<std::string> soon;
  if (page_ == Page::Welcome) soon = {"logo", "leg1", "stop1"};
  else if (s < 8) soon = {"leg" + std::to_string(s + 1), "stop" + std::to_string(s + 1)};
  if (page_ == Page::Crew) soon.push_back("up");
  // A 4K clip that's open takes most of a gigabyte on the graphics card. On a smaller one the place we walk to is opened
  // when the walk starts, which is still seconds ahead.
  if (stage_.gpu()->memory_gb < 5.5) std::erase_if(soon, [](const std::string& c) { return c.starts_with("stop"); });
  film_.keep_only(soon);
  for (auto& c : soon) film_.ready(c, c == "logo" || c.starts_with("stop"));
}

void SetupWindow::set_page(Page p) {
  std::swap(layer_, old_layer_);
  old_page_ = page_;
  old_from_ = now();
  page_ = p;
  at_ = place(p);
  order_.clear();
  hover_ = down_ = drag_ = 0;
  focus_ = 0;
  by_keys_ = false;
  hot_.clear();
  error_.clear();
  bad_field_ = 0;
  caret_from_ = now();
  dirty_ = moved_ = true;
  if (p == Page::Folders || p == Page::Space) find_folders();
  if (p == Page::Invite) focus_ = F_INVITE;
  if (p == Page::Account) focus_ = info_.kind == "device" ? F_PASS : info_.kind == "setup" && info_.crew.empty() ? F_CREW : F_NAME;
  // The fire is heard more the closer we are to it, the forest softer behind the walls.
  const int s = stop_of(p);
  if (s >= 7) {
    sound_.loop("forest", 0.f, 2.4);
    sound_.loop("forest-in", 1.f, 2.4);
    sound_.loop("fire", s == 7 ? 0.7f : 1.f, 2.6);
  } else {
    sound_.loop("forest", 1.f, 0.8);
    sound_.fade_out("forest-in", 0.8);
    sound_.fade_out("fire", 0.8);
  }
}

void SetupWindow::go(Page p, bool back) {
  const int from = stop_of(page_), to = stop_of(p);
  set_page(p);
  old_fade_ = 0.32;
  page_fade_ = 0.8;
  walk_.clear();
  if (to == from) {
    old_fade_ = 0.22;
    page_fade_ = 0.26;
    page_from_ = now() + 0.08;
    return;
  }
  const std::string leg = "leg" + std::to_string(to), stop = to == 0 ? "logo" : "stop" + std::to_string(to);
  if (!back && to == from + 1 && film_on_ && !still_ && film_.has(leg)) {
    film_.walk(leg, stop, 0.25);
    walk_ = leg;
    page_from_ = -1;
    sound_.play(leg);
    return;
  }
  if (film_on_) film_.stand(stop, back ? 0.45 : 0.6);
  page_fade_ = 0.4;
  page_from_ = now() + (back ? 0.1 : 0.3);
  prepare_ahead();
}

void SetupWindow::go_back() {
  switch (page_) {
    case Page::Ask: case Page::Quality: go(Page::Welcome, true); break;
    case Page::Run: press(B_STOP); break;
    case Page::Result: go(Page::Ask, true); break;
    case Page::Change: go(Page::Result, true); break;
    case Page::Old: go(Page::Quality, true); break;
    case Page::Folders: go(custom_ ? Page::Old : Page::Result, true); break;
    case Page::Space: go(Page::Folders, true); break;
    case Page::Start: go(Page::Space, true); break;
    case Page::Crew: go(Page::Start, true); break;
    case Page::Invite: go(Page::Crew, true); break;
    case Page::Account: if (!busy_) go(Page::Invite, true); break;
    default: break;
  }
}

void SetupWindow::primary() {
  int id = 0;
  switch (page_) {
    case Page::Welcome: id = B_REC; break;
    case Page::Ask: case Page::Start: case Page::Crew: id = B_YES; break;
    case Page::Result: id = B_USE; break;
    case Page::Run: return;
    default: id = B_NEXT; break;
  }
  tap();
  press(id);
}

void SetupWindow::use_settings() { go(Page::Folders); }

void SetupWindow::press(int id) {
  if (id == B_MUTE) {
    const bool off = !cfg_.sounds || !cfg_.sound_volume;
    if (off) set_loud(cfg_.sound_volume ? cfg_.sound_volume : 70), tap();
    else cfg_.sounds = false, use_volume();
    dirty_ = true;
    return;
  }
  const auto& qs = quality_templates();
  auto step_quality = [&](int dir) {
    int i = 0;
    for (int k = 0; k < (int)qs.size(); ++k) if (&qs[k] == matching_template(cfg_)) i = k;
    apply_template(cfg_, qs[std::clamp(i + dir, 0, (int)qs.size() - 1)]);
  };
  auto shrink_at = [&] {
    for (int k = 1; k < (int)std::size(kShrinks); ++k) if (cfg_.archive_enabled && cfg_.archive_codec == kShrinks[k].id) return k;
    return 0;
  };
  auto set_shrink = [&](int k) {
    k = std::clamp(k, 0, (int)std::size(kShrinks) - 1);
    cfg_.archive_enabled = k > 0;
    if (k > 0) cfg_.archive_codec = kShrinks[k].id;
  };
  dirty_ = true;
  if (id == B_BACK) return go_back();
  if (id >= C_LOOK) { cfg_.theme = id == C_LOOK ? "forest" : "low"; return; }
  if (id >= C_SHRINK) { set_shrink(id - C_SHRINK); return; }
  if (id >= C_QUALITY) { apply_template(cfg_, qs[std::min<size_t>(id - C_QUALITY, qs.size() - 1)]); return; }
  if (id >= P_LOOK) { cfg_.theme = cfg_.theme == "low" ? "forest" : "low"; return; }
  if (id >= P_SHRINK) { set_shrink(shrink_at() + (id == P_SHRINK ? -1 : 1)); return; }
  if (id >= P_QUALITY) { step_quality(id == P_QUALITY ? -1 : 1); return; }
  switch (page_) {
    case Page::Welcome:
      if (id != B_REC && id != B_CUSTOM) return;
      custom_ = id == B_CUSTOM;
      go(custom_ ? Page::Quality : Page::Ask);
      break;
    case Page::Ask:
      if (id == B_YES) {
        bench_ = {BenchView::Running, 0, L"Getting ready", {}};
        run_named_.clear();
        go(Page::Run);
        if (on_test_start) on_test_start(cfg_);
      } else if (id == B_NO) {
        tested_ = false;
        note_.clear();
        bench_ = {};
        apply_safe(cfg_, stage_.gpu()->vendor_id != 0x1414);
        go(Page::Result);
      }
      break;
    case Page::Run:
      if (id == B_STOP && on_test_stop) on_test_stop();  // its answer brings us back
      break;
    case Page::Result:
      if (id == B_USE) use_settings();
      if (id == B_CHANGE) go(Page::Change);
      break;
    case Page::Change: if (id == B_NEXT) use_settings(); break;
    case Page::Quality: if (id == B_NEXT) go(Page::Old); break;
    case Page::Old: if (id == B_NEXT) use_settings(); break;
    case Page::Folders:
      if (id == B_MAIN_DIR) pick(false);
      else if (id == B_ARCH_DIR) pick(true);
      else if (id == B_NEXT) {
        if (!usable(main_dir_)) { folder_error_ = L"We can\u2019t write in " + short_path(main_dir_) + L". Choose another folder."; return; }
        if (!usable(arch_dir_)) { folder_error_ = L"We can\u2019t write in " + short_path(arch_dir_) + L". Choose another folder."; return; }
        folder_error_.clear();
        if (main_dir_ != paths::recordings(cfg_).wstring()) cfg_.recordings_dir = narrow(main_dir_);
        cfg_.archive_dir = narrow(arch_dir_);
        go(Page::Space);
      }
      break;
    case Page::Space: if (id == B_NEXT) go(Page::Start); break;
    case Page::Start: {
      if (id != B_YES && id != B_NO) return;
      std::string err;
      if (set_start_with_windows(id == B_YES, &err)) cfg_.start_with_windows = id == B_YES;
      else log_warn("first setup: start with Windows: {}", err);
      go(Page::Crew);
      break;
    }
    case Page::Crew:
      if (id == B_YES && crew_name_.empty()) go(Page::Invite);
      else if (id == B_YES || id == B_NO) {  // look up into the light, and the main screen comes out of it
        old_from_ = now();
        std::swap(layer_, old_layer_);
        old_page_ = page_;
        old_fade_ = 0.32;
        page_from_ = -1;
        leaving_ = now();
        if (film_on_ && !still_ && film_.has("up")) {
          film_.walk("up", "stop6", 0.25);
          walk_ = "up";
        }
        sound_.play("up");
        sound_.fade_out("forest", 2.8);
      }
      break;
    case Page::Invite:
      if (id == B_NEXT) {
        if (invite_ok_) go(Page::Account);
        else if (!busy_) {
          if (boxes_[F_INVITE].text.empty()) error_ = L"Paste the line your friend sent you.";
          else check_invite();
        }
      }
      if (id == B_LATER) { joined_ = false; go(Page::In); }
      break;
    case Page::Account:
      if (id == B_NEXT) send_join();
      if (id == B_SHARE) cfg_.share_games = !cfg_.share_games;
      break;
    case Page::In:
      if (id == B_NEXT) finish(true);
      break;
  }
}

void SetupWindow::set_bench(const BenchView& v) {
  if (page_ != Page::Run || finished_) return;
  bench_ = v;
  dirty_ = true;
  if (v.state != BenchView::Done) return;
  if (v.result.cancelled) {
    bench_ = {};
    go(Page::Ask);
    return;
  }
  note_.clear();
  tested_ = !v.result.template_id.empty();
  if (tested_) {
    apply_recommended(cfg_, v.result, true);
  } else {
    apply_safe(cfg_, stage_.gpu()->vendor_id != 0x1414);
    note_ = L"The test couldn\u2019t finish. " + (v.result.error.empty() ? L"" : widen(v.result.error) + L". ") + L"These work on nearly every PC.";
  }
  go(Page::Result);
}

void SetupWindow::finish(bool dissolve) {
  if (std::exchange(finished_, true)) return;
  cfg_.welcome_done = true;
  if (dissolve && stage_.ok()) {
    // See-through first, then the Library appears right behind it.
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_LAYERED);
    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    dissolve_ = now();
    if (on_finish) on_finish(cfg_);
    SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    dissolve_ = now();
    sound_.play("main");
    for (const char* s : {"forest", "forest-in", "fire"}) sound_.fade_out(s, 1.2);
    return;
  }
  if (on_finish) on_finish(cfg_);
  ShowWindow(hwnd_, SW_HIDE);
  PostMessageW(hwnd_, WM_FRAME, 0, 0);  // the pictures stop from their own message, not from inside this one
}

void SetupWindow::close_now() {
  if (page_ == Page::Run && on_test_stop) on_test_stop();
  finish(false);
}

// ---------------------------------------------------------------- folders and space

void SetupWindow::find_folders() {
  if (main_dir_.empty() || page_ == Page::Folders) drives_ = list_drives();
  if (main_dir_.empty()) main_dir_ = paths::recordings(cfg_).wstring();
  if (arch_dir_.empty() && !cfg_.archive_dir.empty()) arch_dir_ = widen(cfg_.archive_dir), arch_touched_ = true;
  if (!arch_touched_) {
    const std::string other = archive_drive(drives_, narrow(w_root(main_dir_)));
    arch_dir_ = other.empty() ? (fs::path(main_dir_).parent_path() / L"archive").wstring() : widen(other) + L"LobbyTapes archive";
    if (same_or_inside(arch_dir_, main_dir_) || same_or_inside(main_dir_, arch_dir_)) arch_dir_ = main_dir_ + L" archive";
  }
  one_drive_ = w_root(main_dir_) == w_root(arch_dir_);
  // What's already there counts as space we have.
  const double used = folder_gb(main_dir_), old = folder_gb(arch_dir_);
  main_free_ = free_gb(main_dir_) + used + (one_drive_ ? old : 0);
  arch_free_ = one_drive_ ? main_free_ : free_gb(arch_dir_) + old;
  if (!cap_touched_) {
    if (cfg_.storage_cap_gb >= main_free_ * 0.6) cfg_.storage_cap_gb = std::max(5, slider_gb(slider_pos(main_free_ / 2, main_free_), main_free_));
    cfg_.archive_cap_gb = suggested_archive_gb(one_drive_ ? main_free_ - cfg_.storage_cap_gb : arch_free_);
  }
  clamp_space();
}

void SetupWindow::clamp_space() {
  const int most = std::max(5, (int)main_free_ - (one_drive_ ? 5 : 0));
  cfg_.storage_cap_gb = std::clamp(cfg_.storage_cap_gb, 5, most);
  cfg_.archive_cap_gb = std::clamp(cfg_.archive_cap_gb, 5, std::max(5, (int)arch_free_ - (one_drive_ ? cfg_.storage_cap_gb : 0)));
}

void SetupWindow::pick(bool archive) {
  std::wstring dir = choose_folder(hwnd_, archive ? arch_dir_ : main_dir_);
  if (dir.empty()) return;
  if (dir.size() <= 3) dir = w_root(dir) + (archive ? L"LobbyTapes archive" : L"LobbyTapes");  // a whole drive: a folder on it
  const std::wstring other = archive ? main_dir_ : arch_dir_;
  dirty_ = true;
  if (same_or_inside(dir, other) || same_or_inside(other, dir)) {
    if (archive || arch_touched_) {
      folder_error_ = L"Pick two folders that aren\u2019t inside each other.";
      return;
    }
  }
  if (!usable(dir)) {
    folder_error_ = L"We can\u2019t write in " + short_path(dir) + L". Choose another folder.";
    return;
  }
  folder_error_.clear();
  (archive ? arch_dir_ : main_dir_) = dir;
  if (archive) arch_touched_ = true;
  find_folders();
}

// ---------------------------------------------------------------- the crew

void SetupWindow::fail(const std::wstring& why, int field) {
  busy_ = false;
  error_ = why;
  bad_field_ = field;
  if (field) focus_ = field;
  dirty_ = true;
}

void SetupWindow::check_invite() {
  invite_ok_ = false;
  found_from_ = -1;
  const std::string typed = narrow(boxes_[F_INVITE].text);
  std::string why;
  const auto inv = parse_invite(typed, &why);
  if (!inv) {
    if (typed.size() > 12) error_ = widen(why);  // still typing: say nothing yet
    return;
  }
  if (busy_ || !hub_) return;
  invite_ = *inv;
  busy_ = true;
  error_.clear();
  auto info = std::make_shared<JoinInfo>();
  hub_->run([info, inv = *inv] {
    CrewHub::Answer a;
    a.ok = JoinDoor(inv).lookup(info.get(), &a.error);
    return a;
  }, [this, info](const CrewHub::Answer& a) {
    if (page_ != Page::Invite) { busy_ = false; return; }
    const auto again = parse_invite(narrow(boxes_[F_INVITE].text), nullptr);
    busy_ = false;
    dirty_ = true;
    if (!again || again->address() != invite_.address() || again->code != invite_.code) {  // changed while we asked
      if (again) check_invite();
      return;
    }
    if (!a.ok) return fail(widen(a.error), F_INVITE);
    if (info->kind == "crew" && info->seats_left <= 0)
      return fail(widen(info->crew) + L" is full right now. Ask its owner to make room, then try again.", F_INVITE);
    info_ = *info;
    invite_ok_ = true;
    found_from_ = now();
    sound_.play("found");
  });
}

void SetupWindow::send_join() {
  if (busy_) return;
  JoinForm f;
  f.password = narrow(boxes_[F_PASS].text);
  if (info_.kind == "device") {
    if (f.password.empty()) return fail(L"Type your password.", F_PASS);
  } else {
    std::string why;
    f.crew_name = trim(narrow(boxes_[F_CREW].text));
    f.display_name = tidy_display_name(narrow(boxes_[F_NAME].text), &why);
    if (info_.kind == "setup" && info_.crew.empty() && f.crew_name.empty()) return fail(L"Give your crew a name.", F_CREW);
    if (f.display_name.empty()) return fail(widen(why), F_NAME);
    f.username = username_from(f.display_name, taken_);
    if (f.password.size() < 8) return fail(L"Use a password of at least 8 characters.", F_PASS);
  }
  busy_ = true;
  error_.clear();
  dirty_ = true;
  auto why = std::make_shared<std::string>();
  hub_->run([f, why, inv = invite_] {
    CrewHub::Answer a;
    a.ok = JoinDoor(inv).join(f, why.get(), &a.error);
    return a;
  }, [this, why, f](const CrewHub::Answer& a) {
    busy_ = false;
    dirty_ = true;
    if (!a.ok) {
      if (*why == "username_taken" && taken_ < 8) {  // someone signs in with that already: the next number
        ++taken_;
        return send_join();
      }
      const bool pass = *why == "wrong_password" || *why == "short_password", name = *why == "name_taken" || *why == "bad_name" || *why == "bad_username";
      return fail(widen(a.error), pass ? F_PASS : name ? F_NAME : *why == "bad_crew_name" ? F_CREW : 0);
    }
    joined_ = true;
    boxes_[F_PASS].set(L"");
    if (info_.kind != "device") info_.name = f.display_name;
    if (info_.crew.empty()) info_.crew = f.crew_name;
    if (on_joined) on_joined();
    if (page_ == Page::Account && !finished_) go(Page::In);
  });
}

// ---------------------------------------------------------------- pictures

void SetupWindow::frame() {
  if (finished_ && dissolve_ < 0) return stop_stage();
  if (!stage_.ok()) return;
  const double t = now(), dt = std::clamp(t - last_, 0.0, 0.1);
  if (dissolve_ >= 0) {
    const double k = (t - dissolve_) / kDissolve;
    if (k >= 1) {
      dissolve_ = -1;
      ShowWindow(hwnd_, SW_HIDE);
      stop_stage();
      return;
    }
    SetLayeredWindowAttributes(hwnd_, 0, (BYTE)std::lround(255 * (1 - ss(k))), LWA_ALPHA);
  }
  if (IsIconic(hwnd_)) return;

  // The film stands still while the PC is tested: the test needs the graphics card for itself.
  frozen_ = in_game_ || (page_ == Page::Run && bench_.state == BenchView::Running && t > page_from_ + 0.5);
  film_.hold(frozen_);
  if (film_on_ && film_.waiting() && t - opened_ > 4) {
    log_warn("first setup: the film doesn't start, going on without it");
    film_on_ = false;
    walk_.clear();
    if (page_from_ < 0) page_from_ = t;
    opened_ = t - 2.2;
    dirty_ = true;
  }
  bool draw = film_on_ && film_.tick(t);

  if (!walk_.empty()) {
    if (leaving_ < 0 && page_from_ < 0 && film_.walk_moving() && film_.walk_time() >= film_.walk_length() - kRise) page_from_ = t;
    if (!film_.walking()) {
      walk_.clear();
      if (page_from_ < 0 && leaving_ < 0) page_from_ = t;
      if (leaving_ < 0) prepare_ahead();
      draw = true;
    }
  } else if (page_ == Page::Welcome && !film_.walking() && !dirty_ && t - opened_ < 1) {
    prepare_ahead();
  }
  if (leaving_ >= 0 && dissolve_ < 0 && !finished_ && t - leaving_ > (walk_.empty() && (!film_on_ || still_) ? 0.35 : 1.65)) finish(true);

  // Buttons light up and go down softly.
  for (int id : order_) {
    float& h = hot_[id];
    const float want = down_ == id ? 1.6f : hover_ == id ? 1.f : 0.f;
    if (h != want) {
      const float step = (float)(dt / 0.14);
      h = h < want ? std::min(want, h + step) : std::max(want, h - step);
      dirty_ = true;
    }
  }
  static bool caret_was = true;
  if (boxes_.count(focus_)) {
    const bool on = std::fmod(t - caret_from_, 1.06) < 0.53;
    if (on != caret_was) caret_was = on, dirty_ = true;
  }
  if (page_ == Page::Welcome && old_page_ == Page::Welcome && (film_.walking() ? film_.walk_time() : t - opened_) < 5.2) dirty_ = true;
  if (page_ == Page::Run && t - last_ > 0.07) dirty_ = true;       // the little wheel, a few times a second
  else if (page_ == Page::Run && !dirty_) { if (!draw) return; }
  if (found_from_ >= 0 && t - found_from_ < 0.6) dirty_ = true;
  if (busy_) dirty_ = true;
  const bool fading = (page_from_ >= 0 && t >= page_from_ && t - page_from_ < page_fade_ + 0.05) || (old_from_ >= 0 && t - old_from_ < old_fade_ + 0.05) ||
                      dissolve_ >= 0 || (!walk_.empty() && draw);
  last_ = t;
  if (draw || dirty_ || moved_ || fading) paint();
}

SetupWindow::Place SetupWindow::place(Page p) const {
  const float W = stage_.width() / stage_.scale(), H = stage_.height() / stage_.scale();
  Place a;
  a.s = std::clamp(std::min(W / 1280, H / 768), 0.74f, 1.5f);
  a.x = p == Page::Invite || p == Page::Account ? W - 1280 * a.s : (W - 1280 * a.s) / 2;
  a.y = (H - 768 * a.s) / 2;
  return a;
}

// How much darker the picture is behind a page, so the words can be read. As in the drafts, on a grid
// half as large again so it never ends in a line.
ComPtr<ID2D1Bitmap1> SetupWindow::shade(Page p, float* strength) {
  struct Oval { float cx, cy, sx, sy, k; };
  Oval o[2] = {{640, 400, 470, 330, 1}, {}};
  int key = 0;
  *strength = 0.42f;
  switch (p) {
    case Page::Welcome: return {};
    case Page::Ask: case Page::Run: case Page::Start: break;
    case Page::Result: case Page::Change: case Page::Old: case Page::Quality: o[0] = {640, 380, 520, 370, 1}; key = 1; *strength = 0.46f; break;
    case Page::Folders: o[0] = {640, 380, 560, 350, 1}; key = 2; *strength = 0.48f; break;
    case Page::Space: o[0] = {640, 400, 560, 400, 1}; key = 3; *strength = 0.52f; break;
    case Page::Crew: o[0] = {640, 60, 620, 140, 0.9f}; o[1] = {640, 690, 420, 110, 0.6f}; key = 4; *strength = 0.55f; break;
    case Page::Invite: case Page::Account: o[0] = {1020, 360, 300, 350, 1}; key = 5; *strength = 0.45f; break;
    case Page::In: o[0] = {640, 190, 470, 230, 1}; key = 6; *strength = 0.62f; break;
  }
  auto& b = shades_[key];
  if (b) return b;
  constexpr int w = 240, h = 144;
  std::vector<UINT32> px(w * h);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float X = -320 + (x + 0.5f) * 8, Y = -192 + (y + 0.5f) * 8;
      float g = 0;
      for (auto& q : o)
        if (q.k > 0) g = std::max(g, q.k * std::exp(-std::pow((X - q.cx) * (X - q.cx) / (q.sx * q.sx), 1.4f) - std::pow((Y - q.cy) * (Y - q.cy) / (q.sy * q.sy), 1.3f)));
      px[y * w + x] = (UINT32)std::lround(g * 255) << 24;
    }
  const auto pr = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
  stage_.dc()->CreateBitmap({w, h}, px.data(), w * 4, &pr, &b);
  return b;
}

void SetupWindow::paint(const fs::path& png) {
  auto* dc = stage_.dc();
  if (!layer_ || !old_layer_) return;
  const double t = now();
  at_ = place(page_);
  if (dirty_ && leaving_ < 0) {
    dirty_ = false;
    stage_.draw_on(layer_.Get());
    cv_.begin_on(dc, stage_.width() / stage_.scale(), stage_.height() / stage_.scale());
    dc->SetTransform(D2D1::Matrix3x2F::Scale(at_.s, at_.s) * D2D1::Matrix3x2F::Translation(at_.x, at_.y));
    order_.clear();
    paint_page();
    cv_.end_on();
    stage_.done();
  }
  film_.fit();
  if (!stage_.begin()) return;
  dc->Clear(rgb(0x05070B));
  const float W = stage_.width() / stage_.scale(), H = stage_.height() / stage_.scale();
  if (film_on_) {
    film_.draw();
  } else {
    // No film here: the app's own night colours, softly lit.
    D2D1_GRADIENT_STOP st[3] = {{0, rgb(0x2A2350)}, {0.55f, rgb(0x141029)}, {1, rgb(0x0A0815)}};
    ComPtr<ID2D1GradientStopCollection> c;
    ComPtr<ID2D1RadialGradientBrush> b;
    dc->CreateGradientStopCollection(st, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c);
    if (c) dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({W * 0.5f, H * 0.2f}, {0, 0}, W * 0.75f, H * 0.9f), c.Get(), &b);
    if (b) dc->FillRectangle({0, 0, W, H}, b.Get());
  }

  // The pages stand in the forest: while we walk they're seen from where we are.
  const int at = walk_.empty() ? -1 : (int)std::floor(film_.walk_time() * 30 + 0.001);
  auto seen_from = [&](bool leaving, float* m) {
    if (at < 0) return false;
    auto it = walks_.find(walk_);
    if (it == walks_.end()) return false;
    const auto& v = leaving ? it->second.leaving : it->second.coming;
    const int i = std::clamp(leaving ? at : at - it->second.from, 0, (int)v.size() - 1);
    if (v.empty()) return false;
    // From the film's 1280 x 768 to this window, which shows its middle.
    const auto& q = v[i];
    const float c = std::max(W / 1280, H / 768), ox = W / 2 - 640 * c, oy = H / 2 - 384 * c;
    float a[9];  // q after (x - o) / c
    for (int r = 0; r < 3; ++r) {
      a[r * 3] = q[r * 3] / c;
      a[r * 3 + 1] = q[r * 3 + 1] / c;
      a[r * 3 + 2] = q[r * 3 + 2] - (q[r * 3] * ox + q[r * 3 + 1] * oy) / c;
    }
    for (int k = 0; k < 3; ++k) {
      m[k] = c * a[k] + ox * a[6 + k];
      m[3 + k] = c * a[3 + k] + oy * a[6 + k];
      m[6 + k] = a[6 + k];
    }
    return true;
  };
  auto show = [&](ID2D1Bitmap1* layer, Page p, float k, bool leaving) {
    if (k <= 0) return;
    float m[9];
    const bool far_away = seen_from(leaving, m);
    float dark = 0;
    if (auto b = shade(p, &dark)) {
      const Place a = place(p);
      const D2D1_RECT_F r{a.x - 320 * a.s, a.y - 192 * a.s, a.x + 1600 * a.s, a.y + 960 * a.s};
      if (far_away) {
        const float cells[16] = {m[0], m[3], 0, m[6], m[1], m[4], 0, m[7], 0, 0, 1, 0, m[2], m[5], 0, m[8]};
        D2D1_MATRIX_4X4_F q;
        std::memcpy(&q, cells, sizeof(q));
        dc->DrawBitmap(b.Get(), &r, dark * k, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, &q);
      } else {
        dc->DrawBitmap(b.Get(), &r, dark * k, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
      }
    }
    stage_.draw_layer(layer, k, far_away ? m : nullptr);
  };
  if (old_from_ >= 0) {
    const double k = 1 - ss((t - old_from_) / old_fade_);
    if (k <= 0) old_from_ = -1;
    show(old_layer_.Get(), old_page_, (float)k, true);
  }
  if (leaving_ < 0 && page_from_ >= 0)
    show(layer_.Get(), page_, page_fade_ > 0 ? (float)ss((t - page_from_) / page_fade_) : 1.f, false);
  volume_mark();
  moved_ = false;
  if (!stage_.present(png)) {  // the graphics card was reset: from the start of this page
    film_.close();
    cv_.forget();
    over_.forget();
    shades_.clear();
    layer_.Reset();
    old_layer_.Reset();
    stage_.destroy();
    walk_.clear();
    if (!start_stage()) return finish(false);
    if (film_on_) film_.stand(page_ == Page::Welcome ? "logo" : "stop" + std::to_string(stop_of(page_)), 0);
    page_from_ = t;
    dirty_ = moved_ = true;
  }
}

// ---------------------------------------------------------------- drawing helpers

float SetupWindow::hot(int id) const {
  auto it = hot_.find(id);
  return it == hot_.end() ? 0 : it->second;
}

void SetupWindow::shadowed(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT al, float a,
                           float blur, float shade, float drop) {
  if (s.empty() || a <= 0) return;
  auto* dc = stage_.dc();
  ComPtr<ID2D1Effect> fx;
  ComPtr<ID2D1CommandList> list;
  ComPtr<ID2D1Image> was;
  if (SUCCEEDED(dc->CreateEffect(CLSID_D2D1Shadow, &fx)) && SUCCEEDED(dc->CreateCommandList(&list))) {
    dc->GetTarget(&was);
    D2D1_MATRIX_3X2_F m;
    dc->GetTransform(&m);
    dc->SetTarget(list.Get());
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    cv_.text(s, r, size, c, 1, w, al);
    list->Close();
    dc->SetTarget(was.Get());
    dc->SetTransform(m);
    fx->SetInput(0, list.Get());
    fx->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, blur / 2);
    fx->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(3 / 255.f, 7 / 255.f, 9 / 255.f, shade * a));
    dc->DrawImage(fx.Get(), D2D1_POINT_2F{0, drop});
  }
  cv_.text(s, r, size, c, a, w, al);
}

void SetupWindow::title(const std::wstring& s, float y, float size, float a) {
  const bool hut = page_ == Page::Invite || page_ == Page::Account;
  const float room = size * 0.14f;  // above and below: Segoe UI's g and y hang lower than the line, and what's outside is cut off
  const D2D1_RECT_F r = hut ? rect(800, y - room, 460, size * 1.2f + 2 * room) : rect(140, y - room, 1000, size * 1.2f + 2 * room);
  float sz = size;  // a long crew name gets smaller letters rather than dots
  while (sz > size * 0.6f && cv_.text_width(s, sz, DWRITE_FONT_WEIGHT_EXTRA_BOLD) > r.right - r.left - 6) sz -= 2;
  shadowed(s, r, sz, kWhite, DWRITE_FONT_WEIGHT_EXTRA_BOLD, hut ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_CENTER, a, 34, 0.85f, 3);
}

void SetupWindow::sub(const std::wstring& s, float y, float size, UINT32 c) {
  const bool hut = page_ == Page::Invite || page_ == Page::Account;
  shadowed(s, hut ? rect(800, y, 460, size * 1.5f) : rect(100, y, 1080, size * 1.5f), size, c, DWRITE_FONT_WEIGHT_NORMAL,
           hut ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_CENTER, 1, 16, 0.95f, 1);
}

void SetupWindow::panel(D2D1_RECT_F r, UINT32 c, float a) {
  cv_.fill(r, c, a, 22);
  cv_.stroke(r, 0xFFFFFF, 0.13f, 22, 1);
}

void SetupWindow::button(int id, D2D1_RECT_F r, const std::wstring& s, bool main, bool enabled, float size) {
  const float h = enabled ? hot(id) : 0, press = std::max(0.f, h - 1) / 0.6f, k = 1 - 0.03f * press, lit = std::min(h, 1.f), on = enabled ? 1.f : 0.38f;
  const float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, hw = (r.right - r.left) / 2 * k, hh = (r.bottom - r.top) / 2 * k;
  const D2D1_RECT_F q{cx - hw, cy - hh, cx + hw, cy + hh};
  if (main) {
    for (int i = 4; i > 0; --i)  // a soft glow under it
      cv_.fill({q.left - i * 3.f, q.top - i * 2.f + 5, q.right + i * 3.f, q.bottom + i * 3.f + 5}, 0x6E78FF, (0.035f + 0.03f * lit) * on, 14 + i * 3.f);
    cv_.hgrad(q, kCyan, kViolet, on, 14);
    if (lit > 0) cv_.fill(q, 0xFFFFFF, 0.16f * lit, 14);
  } else {
    cv_.fill(q, page_ == Page::Crew ? 0x0E1016 : 0xFFFFFF, page_ == Page::Crew ? 0.62f : 0.07f, 14);
    if (lit > 0) cv_.fill(q, 0xFFFFFF, 0.09f * lit, 14);
    cv_.stroke(q, 0xFFFFFF, 0.18f + 0.18f * lit, 14, 1);
  }
  cv_.text(s, {q.left + 12, q.top - 1, q.right - 12, q.bottom - 1}, size, main ? kInk : kWhite, enabled ? 1.f : main ? 0.7f : 0.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
           DWRITE_TEXT_ALIGNMENT_CENTER);
  if (!enabled) return;
  if (by_keys_ && focus_ == id) cv_.stroke({r.left - 5, r.top - 5, r.right + 5, r.bottom + 5}, 0xFFFFFF, 0.9f, 18, 2);
  cv_.hit(r, id);
  order_.push_back(id);
}

void SetupWindow::link(int id, D2D1_RECT_F r, const std::wstring& s, float size, bool centred) {
  const float h = std::min(1.f, hot(id)), w = cv_.text_width(s, size), x = centred ? (r.left + r.right - w) / 2 : r.left, m = (r.top + r.bottom) / 2;
  shadowed(s, {x, r.top, x + w + 4, r.bottom}, size, h > 0.5f ? 0xFFFFFF : 0xD9D6E8, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, 1, 14, 0.95f, 1);
  cv_.line({x, m + size * 0.72f}, {x + w, m + size * 0.72f}, 0xFFFFFF, 0.35f + 0.45f * h, 1);
  const D2D1_RECT_F q{x - 10, r.top - 4, x + w + 10, r.bottom + 4};
  if (by_keys_ && focus_ == id) cv_.stroke(q, 0xFFFFFF, 0.9f, 8, 2);
  cv_.hit(q, id);
  order_.push_back(id);
}

void SetupWindow::icon(const char* d, float x, float y, float size, float width, bool dot) {
  static std::map<const char*, ComPtr<ID2D1PathGeometry>> all;
  auto& g = all[d];
  if (!g) g = svg_path(d);
  auto* dc = stage_.dc();
  D2D1_MATRIX_3X2_F m;
  dc->GetTransform(&m);
  dc->SetTransform(D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&m));
  D2D1_GRADIENT_STOP st[2] = {{0, rgb(kCyan)}, {1, rgb(kViolet)}};
  ComPtr<ID2D1GradientStopCollection> c;
  ComPtr<ID2D1LinearGradientBrush> b;
  ComPtr<ID2D1StrokeStyle> round;
  d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
  dc->CreateGradientStopCollection(st, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c);
  if (c) dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, 0}, {size, size}), c.Get(), &b);
  if (g && b) dc->DrawGeometry(g.Get(), b.Get(), width, round.Get());
  if (dot && b) dc->FillEllipse({{size / 2, size / 2}, size * 0.145f, size * 0.145f}, b.Get());
  dc->SetTransform(m);
}

void SetupWindow::tick_mark(float x, float y) {
  cv_.line({x + 4, y + 10.5f}, {x + 8, y + 14.5f}, 0x4ADE80, 1, 2.4f);
  cv_.line({x + 8, y + 14.5f}, {x + 16, y + 5.5f}, 0x4ADE80, 1, 2.4f);
}

void SetupWindow::field(int id, D2D1_RECT_F r, const std::wstring& hint, bool secret, bool mark, size_t limit) {
  auto& b = boxes_[id];
  b.hint = hint;
  b.secret = secret;
  b.limit = limit;
  const bool f = focus_ == id && active_ && !busy_;
  b.paint(cv_, r, f, std::fmod(now() - caret_from_, 1.06) < 0.53, mark);
  if (bad_field_ == id) cv_.stroke(r, 0xFBBF24, 0.9f, 14, 1.5f);
  if (busy_) return;
  cv_.hit(r, id);
  order_.push_back(id);
}

void SetupWindow::slider(int id, float x, float y, float w, double pos) {
  const float h = std::min(1.f, hot(id)), e = x + w * (float)std::clamp(pos, 0.0, 1.0);
  cv_.fill({x, y, x + w, y + 10}, 0xFFFFFF, 0.13f, 5);
  if (e - x > 10) {
    // Its colours belong to the whole line, not to the part that's filled.
    cv_.push_clip({x, y, e, y + 10});
    cv_.hgrad({x, y, x + w, y + 10}, kCyan, kViolet, 1, 5);
    cv_.pop_clip();
  }
  cv_.circle({e, y + 6.5f}, 15.5f, 0x000000, 0.28f);
  cv_.circle({e, y + 5}, 13 + 1.2f * h, 0xFFFFFF);
  if (by_keys_ && focus_ == id) cv_.stroke({e - 19, y - 14, e + 19, y + 24}, 0xFFFFFF, 0.9f, 19, 2);
  cv_.hit({x - 14, y - 16, x + w + 14, y + 26}, id);
  order_.push_back(id);
}

void SetupWindow::faces(const std::vector<std::string>& names, float x, float y, float size, bool centred, bool me) {
  const int n = (int)std::min<size_t>(names.size(), 6);
  const float gap = size * 0.82f, all = gap * std::max(0, n - 1) + size;
  if (centred) x = 640 - all / 2;
  else x -= all;
  for (int i = 0; i < n; ++i) {
    const D2D1_POINT_2F c{x + gap * i + size / 2, y + size / 2};
    cv_.circle(c, size / 2, 0x100E12);
    if (me && i == n - 1) cv_.hgrad({c.x - size / 2 + 2.5f, c.y - size / 2 + 2.5f, c.x + size / 2 - 2.5f, c.y + size / 2 - 2.5f}, kCyan, kViolet, 1, size / 2 - 2.5f);
    else cv_.circle(c, size / 2 - 2.5f, kFaces[i % std::size(kFaces)]);
    cv_.text(first_letter(names[i]), {c.x - size / 2, c.y - size / 2 - 1, c.x + size / 2, c.y + size / 2 - 1}, size * 0.39f, 0x10121A, 1, DWRITE_FONT_WEIGHT_BOLD,
             DWRITE_TEXT_ALIGNMENT_CENTER);
  }
}

std::wstring SetupWindow::said_quality(const Config& c) const {
  return c.max_height > 0 ? std::format(L"{}p at {} fps", c.max_height, c.fps) : std::format(L"Your screen\u2019s size at {} fps", c.fps);
}

namespace {
constexpr float kVolW = 196, kVolFrom = 52, kVolTo = 168;  // the volume's own numbers: from the window's right edge
}

void SetupWindow::use_volume() { sound_.set_volume(cfg_.sounds ? Ambience::gain_of(cfg_.sound_volume) : 0.f); }

void SetupWindow::set_loud(int volume) {
  cfg_.sound_volume = std::clamp(volume, 0, 100);
  cfg_.sounds = true;
  use_volume();
  dirty_ = true;
}

int SetupWindow::volume_at(D2D1_POINT_2F p, double* pos) const {
  const float x = (p.x - (stage_.width() / stage_.scale() - kVolW * at_.s)) / at_.s, y = p.y / at_.s;
  *pos = (x - kVolFrom) / (kVolTo - kVolFrom);
  if (y < 12 || y > 58 || x < 6 || x > kVolW - 8) return 0;
  return x < kVolFrom - 10 ? B_MUTE : S_VOLUME;
}

void SetupWindow::volume_mark() {
  auto* dc = stage_.dc();
  const float W = stage_.width() / stage_.scale(), H = stage_.height() / stage_.scale(), y = 35;
  float a = 1;  // on the first page it comes with the words
  if (page_ == Page::Welcome && old_page_ == Page::Welcome) a = (float)ss(((film_on_ && !still_ ? (film_.walking() ? film_.walk_time() : 99) : now() - opened_ + 2.2) - 2.3) / 0.6);
  if (a <= 0) return;
  over_.begin_on(dc, W, H);
  dc->SetTransform(D2D1::Matrix3x2F::Scale(at_.s, at_.s) * D2D1::Matrix3x2F::Translation(W - kVolW * at_.s, 0));
  const bool off = !cfg_.sounds || !cfg_.sound_volume;
  const float mute = std::min(1.f, hot(B_MUTE)), held = drag_ == S_VOLUME ? 1 : std::min(1.f, hot(S_VOLUME));
  over_.fill({8, y - 21, kVolW - 10, y + 21}, 0x0C0E14, (0.42f + 0.2f * std::max(mute, held)) * a, 21);
  const UINT32 ink = off ? 0xA9A5BC : 0xFFFFFF;
  ui::icon(over_, kIconSpeaker, 20, y - 10, 20, ink, (0.85f + 0.15f * mute) * a, false, 1.8f);
  ui::icon(over_, off ? kIconSilent : kIconSound, 20, y - 10, 20, ink, (0.85f + 0.15f * mute) * a, false, 1.8f);
  const float e = kVolFrom + (kVolTo - kVolFrom) * (cfg_.sounds ? cfg_.sound_volume : 0) / 100.f;
  over_.fill({kVolFrom, y - 3, kVolTo, y + 3}, 0xFFFFFF, 0.2f * a, 3);
  if (e > kVolFrom + 3) over_.hgrad({kVolFrom, y - 3, e, y + 3}, kCyan, kViolet, a, 3);
  over_.circle({e, y}, 8 + held, 0xFFFFFF, a);
  if (by_keys_ && focus_ == S_VOLUME) over_.stroke({e - 13, y - 13, e + 13, y + 13}, 0xFFFFFF, 0.9f, 13, 2);
  if (by_keys_ && focus_ == B_MUTE) over_.stroke({15, y - 15, 45, y + 15}, 0xFFFFFF, 0.9f, 15, 2);
  over_.end_on();
  dc->SetTransform(D2D1::Matrix3x2F::Identity());
}

void SetupWindow::page_marks() {
  const float left = -at_.x / at_.s, top = -at_.y / at_.s, bottom = (stage_.height() / stage_.scale() - at_.y) / at_.s;
  const int stop = stop_of(page_);
  if (page_ != Page::Welcome && page_ != Page::Run && page_ != Page::In) {
    const float h = std::min(1.f, hot(B_BACK)), x = left + 30 - 2 * h, y = top + 24;
    cv_.line({x + 11, y + 5.5f}, {x + 5.5f, y + 11}, kWhite, 1, 2);
    cv_.line({x + 5.5f, y + 11}, {x + 11, y + 16.5f}, kWhite, 1, 2);
    shadowed(L"Back", {left + 56, y, left + 130, y + 22}, 15, h > 0.5f ? 0xFFFFFF : 0xD9D6E8, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, 1, 10, 0.9f, 1);
    const D2D1_RECT_F r{left + 16, top + 14, left + 112, top + 56};
    if (by_keys_ && focus_ == B_BACK) cv_.stroke(r, 0xFFFFFF, 0.9f, 10, 2);
    cv_.hit(r, B_BACK);
    order_.push_back(B_BACK);
  }
  if (stop < 1 || stop > 6) return;
  const float w = 26 + 5 * 7 + 5 * 9 + 26, y = bottom - 54;
  float x = 640 - w / 2;
  cv_.fill({x, y, x + w, y + 23}, 0x0C0E14, 0.62f, 11.5f);
  x += 13;
  for (int i = 1; i <= 6; ++i) {
    const float e = i == stop ? 26 : 7;
    if (i == stop) cv_.hgrad({x, y + 8, x + e, y + 15}, kCyan, kViolet, 1, 3.5f);
    else cv_.fill({x, y + 8, x + e, y + 15}, 0xFFFFFF, 0.42f, 3.5f);
    x += e + 9;
  }
}

// ---------------------------------------------------------------- the pages

void SetupWindow::paint_page() {
  switch (page_) {
    case Page::Welcome: welcome_page(); break;
    case Page::Ask: ask_page(); break;
    case Page::Run: run_page(); break;
    case Page::Result: result_page(); break;
    case Page::Change: change_page(); break;
    case Page::Quality: quality_page(); break;
    case Page::Old: old_page(); break;
    case Page::Folders: folders_page(); break;
    case Page::Space: space_page(); break;
    case Page::Start: start_page(); break;
    case Page::Crew: crew_page(); break;
    case Page::Invite: invite_page(); break;
    case Page::Account: account_page(); break;
    case Page::In: in_page(); break;
  }
  page_marks();
  order_.push_back(B_MUTE);
  order_.push_back(S_VOLUME);
}

void SetupWindow::welcome_page() {
  // The words come in one after the other once the logo stands there (2.3 s into the film).
  const double t = film_on_ && !still_ ? (film_.walking() ? film_.walk_time() : 99) : now() - opened_ + 2.2;
  auto in = [&](double at, float rise, float* dy) {
    *dy = (float)((1 - out3((t - at) / 0.65)) * rise);
    return (float)ss((t - at) / 0.45);
  };
  float dy = 0;
  if (float a = in(2.3, 8, &dy); a > 0) {
    const wchar_t* name = L"LOBBY TAPES";
    float w = 0;
    for (const wchar_t* c = name; *c; ++c) w += cv_.text_width(std::wstring(1, *c), 15, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 7;
    float x = 640 - (w - 7) / 2;
    for (const wchar_t* c = name; *c; ++c) {
      const std::wstring s(1, *c);
      const float cw = cv_.text_width(s, 15, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      shadowed(s, {x, 330 + dy, x + cw + 4, 352 + dy}, 15, 0xD9D6E8, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, a, 12, 0.95f, 1);
      x += cw + 7;
    }
  }
  {
    const std::wstring s = L"Welcome aboard";
    if (t > 3.6) {
      title(s, 356, 66);
    } else if (t > 2.3) {
      float x = 640 - cv_.text_width(s, 66, DWRITE_FONT_WEIGHT_EXTRA_BOLD) / 2;
      for (size_t i = 0; i < s.size(); ++i) {
        const double at = 2.34 + i * 0.028;
        const float a = (float)ss((t - at) / 0.35), d = (float)((1 - out3((t - at) / 0.55)) * 22);
        // Up to and with this letter minus up to it: keeps the letters' own spacing.
        const float x1 = x + cv_.text_width(s.substr(0, i), 66, DWRITE_FONT_WEIGHT_EXTRA_BOLD);
        shadowed(s.substr(i, 1), {x1, 356 + d, x1 + 90, 356 + d + 79}, 66, kWhite, DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, a, 34, 0.8f, 3);
      }
    }
  }
  if (float a = in(2.8, 14, &dy); a > 0)
    shadowed(L"Just play. We\u2019ll catch the big moments.", rect(140, 438 + dy, 1000, 30), 20, 0xE3E1EE, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, a, 16, 0.95f, 1);
  auto card = [&](int id, float x, double at, const wchar_t* name, const wchar_t* what, bool first) {
    const float a = in(at, 34, &dy), h = std::min(1.f, hot(id)), press = std::max(0.f, hot(id) - 1) / 0.6f;
    if (a <= 0) return;
    const float up = dy - 4 * h + 2 * press;
    const D2D1_RECT_F r{x, 528 + up, x + 372, 666 + up};
    for (int i = 5; i > 0; --i)
      cv_.fill({r.left - i * 4.f, r.top - i * 2.f + 8, r.right + i * 4.f, r.bottom + i * 4.f + 8}, h > 0 ? 0x3A5FA8 : 0x000000, (0.05f + 0.02f * h) * a, 20 + i * 4.f);
    cv_.fill(r, h > 0.5f ? 0x1A202E : 0x0C0E14, (0.74f + 0.08f * h) * a, 20);
    cv_.stroke(r, 0xFFFFFF, 0.14f * a, 20, 1);
    if (first || h > 0) {
      const float g = first ? 0.75f + 0.25f * h : 0.8f * h;
      D2D1_GRADIENT_STOP st[2] = {{0, rgb(kCyan, g * a)}, {1, rgb(kViolet, g * a)}};
      ComPtr<ID2D1GradientStopCollection> c;
      ComPtr<ID2D1LinearGradientBrush> b;
      stage_.dc()->CreateGradientStopCollection(st, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c);
      if (c) stage_.dc()->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({r.left, r.top}, {r.right, r.bottom}), c.Get(), &b);
      if (b) stage_.dc()->DrawRoundedRectangle({{r.left - 0.5f, r.top - 0.5f, r.right + 0.5f, r.bottom + 0.5f}, 20.5f, 20.5f}, b.Get(), 2);
    }
    cv_.text(name, {r.left + 28, r.top + 23, r.right - 60, r.top + 55}, 23, kWhite, a, DWRITE_FONT_WEIGHT_BOLD);
    cv_.para(what, {r.left + 28, r.top + 61, r.right - 24, r.bottom - 8}, 15.5f, kSoft, a);
    const float ax = r.right - 48 + 5 * h, ay = r.top + 41;
    cv_.line({ax + 4, ay}, {ax + 18, ay}, kWhite, a, 2);
    cv_.line({ax + 12, ay - 6}, {ax + 18, ay}, kWhite, a, 2);
    cv_.line({ax + 12, ay + 6}, {ax + 18, ay}, kWhite, a, 2);
    if (by_keys_ && focus_ == id) cv_.stroke({r.left - 6, r.top - 6, r.right + 6, r.bottom + 6}, 0xFFFFFF, 0.9f, 25, 2);
    cv_.hit(r, id);
    order_.push_back(id);
  };
  card(B_REC, 256, 3.05, L"Recommended", L"We set it all up for you. With your OK, a quick test finds the best video quality for this PC.", true);
  card(B_CUSTOM, 652, 3.17, L"Custom", kThemes ? L"Choose it yourself: video quality, old recordings, your look and your folders."
                                                 : L"Choose it yourself: video quality, what happens to old recordings, and your folders.", false);
  if (float a = in(3.6, 8, &dy); a > 0)
    shadowed(L"You can change everything later in Settings.", rect(140, 694 + dy, 1000, 20), 14, 0xB9B6C8, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, a, 10, 0.95f, 1);
}

static const char* kClock = "M2.5 11a8.5 8.5 0 1 0 17 0a8.5 8.5 0 1 0 -17 0M11 6.5V11l3 2";
static const char* kBin = "M4 6h14M8.5 6V3.8h5V6M6 6l.9 12.2h8.2L16 6";
static const char* kShield = "M11 2.8l7 2.8v5c0 4.2-2.9 7.2-7 8.6-4.1-1.4-7-4.4-7-8.6v-5z";
static const char* kTray = "M4 13.5V17a1.5 1.5 0 0 0 1.5 1.5h11A1.5 1.5 0 0 0 18 17v-3.5M11 3v9.5M7 9l4 4 4-4";
static const char* kRing = "M2.7 11a8.3 8.3 0 1 0 16.6 0a8.3 8.3 0 1 0 -16.6 0";
static const char* kKnobs = "M3.5 7h8.9M16.6 7h1.9M3.5 15h1.9M9.6 15h8.9M12.4 7a2.1 2.1 0 1 0 4.2 0a2.1 2.1 0 1 0 -4.2 0M5.4 15a2.1 2.1 0 1 0 4.2 0a2.1 2.1 0 1 0 -4.2 0";
static const char* kCamera = "M5.5 6h8.5a3 3 0 0 1 3 3v8a3 3 0 0 1 -3 3h-8.5a3 3 0 0 1 -3 -3v-8a3 3 0 0 1 3 -3zM17 11l6.5-3.6v11.2L17 15z";
static const char* kBox = "M3 5h20v5H3zM5 10v11h16V10M10.5 14.5h5";
static const char* kTree = "M13 3l7 8h-3.6l4.6 6.5H5L9.6 11H6zM13 17.5V23";
static const char* kDrive = "M5.5 7h15a3 3 0 0 1 3 3v6a3 3 0 0 1 -3 3h-15a3 3 0 0 1 -3 -3v-6a3 3 0 0 1 3 -3zM17 13h2.5M6.5 13h5";

void SetupWindow::ask_page() {
  title(L"Can we test your PC?", 196, 50);
  sub(L"We\u2019ll record and shrink a short made-up video, then pick what suits this PC.", 266, 19);
  panel(rect(352, 326, 576, 176));
  const std::pair<const char*, const wchar_t*> rows[] = {
      {kClock, L"Takes less than a minute"}, {kBin, L"The test video is deleted afterwards"}, {kShield, L"Nothing leaves your PC"}};
  for (int i = 0; i < 3; ++i) {
    const float y = 327 + 58.f * i;
    if (i) cv_.line({353, y}, {927, y}, 0xFFFFFF, 0.08f);
    icon(rows[i].first, 382, y + 18, 22, 2);
    cv_.text(rows[i].second, rect(422, y, 480, 57), 16.5f, kWhite, 1, DWRITE_FONT_WEIGHT_MEDIUM);
  }
  button(B_YES, rect(352, 528, 280, 52), L"Yes, test my PC", true);
  button(B_NO, rect(648, 528, 280, 52), L"No, use safe settings", false);
  sub(L"Best with no game running.", 596, 14.5f, kSoft);
}

void SetupWindow::run_page() {
  title(L"Testing your PC", 196, 50);
  sub(L"Hang on, this won\u2019t take long.", 266, 19);
  panel(rect(352, 326, 576, 268));
  const BenchResult& r = bench_.result;
  const std::string text = narrow(bench_.text);
  const bool recording = text.starts_with("Recording"), shrinking = text.starts_with("Shrinking");
  struct Row { std::wstring name; int state; std::wstring said; };  // 0 later, 1 now, 2 done
  Row rows[4];
  rows[0] = {L"Drive speed", recording || shrinking ? 2 : 1, r.disk_mb_s > 0 ? std::format(L"{:.0f} MB a second", r.disk_mb_s) : L""};
  std::wstring rec = L"Recording";
  if (recording) {
    if (run_named_.empty()) run_named_ = {L""};
    run_named_[0] = bench_.text;
  }
  if (!run_named_.empty() && !run_named_[0].empty()) rec = run_named_[0];
  const bool smooth = !r.steps.empty() && judge(r.steps.back(), r.disk_mb_s) == BenchVerdict::Pass;
  rows[1] = {rec, shrinking ? 2 : recording ? 1 : 0, smooth ? L"Smooth" : L"Had some trouble"};
  auto arch = [&](const char* codec, const wchar_t* name, const char* words) {
    Row q{std::wstring(L"Shrinking with ") + name, text.find(words) != std::string::npos && shrinking ? 1 : 0, L""};
    for (auto& a : r.archive)
      if (a.codec == codec) {
        q.state = 2;
        const auto v = judge(a);
        q.said = v == ArchiveVerdict::Pass ? L"An hour takes " + widen(archive_takes(a.speed))
                 : v == ArchiveVerdict::TooSlow ? L"Works, but slow" : v == ArchiveVerdict::CantPlay ? L"Windows can\u2019t play it here"
                 : v == ArchiveVerdict::NoEncoder ? L"Not on this PC" : L"Didn\u2019t work here";
      }
    return q;
  };
  rows[2] = arch("av1", L"AV1", "AV1");
  rows[3] = arch("vvc", L"H.266", "H.266");
  for (int i = 0; i < 4; ++i) {
    const float y = 327 + 52.f * i, a = rows[i].state ? 1.f : 0.45f;
    if (i) cv_.line({353, y}, {927, y}, 0xFFFFFF, 0.08f);
    const D2D1_POINT_2F c{392, y + 26};
    if (rows[i].state == 2) {
      tick_mark(382, y + 16);
    } else if (rows[i].state == 1) {
      const double turn = std::fmod(now() * 1.1, 1.0) * 2 * 3.14159265;
      for (int k = 0; k < 22; ++k) {
        const float u = (float)(turn + k * 0.2);
        cv_.circle({c.x + 7.5f * std::cos(u), c.y + 7.5f * std::sin(u)}, 1.25f, k < 11 ? kViolet : kCyan, (k + 1) / 22.f);
      }
    } else {
      cv_.stroke({c.x - 6.5f, c.y - 6.5f, c.x + 6.5f, c.y + 6.5f}, 0x8F8CA0, a, 6.5f, 2);
    }
    cv_.text(rows[i].name, rect(420, y, 300, 51), 16.5f, kWhite, a, DWRITE_FONT_WEIGHT_MEDIUM);
    if (rows[i].state == 2) cv_.text(rows[i].said, rect(620, y, 278, 51), 15, kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  }
  cv_.fill(rect(382, 560, 516, 8), 0xFFFFFF, 0.12f, 4);
  const float w = 516 * (float)std::clamp(bench_.done, 0.0, 1.0);
  if (w > 8) cv_.hgrad(rect(382, 560, w, 8), kCyan, kViolet, 1, 4);
  button(B_STOP, rect(560, 618, 160, 46), L"Stop", false);
}

void SetupWindow::result_row(int n, const char* ic, const std::wstring& what, const std::wstring& value, const std::wstring& right, const std::wstring& below, float top) {
  const float y = top + 1 + 86.f * n;
  if (n) cv_.line({313, y}, {967, y}, 0xFFFFFF, 0.08f);
  icon(ic, 342, y + 30, 26, 2.2f);
  cv_.text(what, rect(386, y + 18, 260, 21), 14.5f, kQuiet);
  cv_.text(value, rect(386, y + 39, 260, 27), 19, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  const float ry = below.empty() ? y + 32 : y + 21;
  cv_.text(right, rect(560, ry, 378, 21), 15, kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  cv_.text(below, rect(560, ry + 21, 378, 21), 14.5f, kQuiet, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void SetupWindow::result_page() {
  const BenchResult& r = bench_.result;
  const float top = kThemes ? 228 : 271;
  title(tested_ ? L"Here\u2019s what we suggest" : L"Safe settings", top - 116, 50);
  std::wstring said = !note_.empty() ? note_ : L"These work on nearly every PC. You can test yours later in Settings.";
  if (tested_) said = r.struggles ? L"Recording had some trouble here, so this is the lightest there is."
                    : r.on_battery ? L"Your PC recorded smoothly. It\u2019s on battery: test again later for a fairer result."
                                   : L"Your PC recorded smoothly, with plenty of room left for the game.";
  sub(said, top - 50, 19);
  const int rows = 2 + tested_ + kThemes;
  panel(rect(312, top, 656, 86.f * rows + 2));
  const auto* t = matching_template(cfg_);
  std::wstring size = said_quality(cfg_);
  if (tested_) for (auto& s : r.steps) if (s.template_id == r.template_id && t && r.template_id == t->id) size = std::format(L"{}p at {} fps", s.height, s.fps);
  result_row(0, kCamera, L"Recording quality", t ? widen(t->name) : L"Your own", size, std::format(L"about {:.1f} GB an hour", hour_gb(cfg_)), top);
  std::wstring shrink = L"Off", how = L"Old recordings stay as they are", why = tested_ ? widen(archive_note(r)) : L"The test finds out if this PC can shrink them";
  if (cfg_.archive_enabled) {
    shrink = widen(codec_name(cfg_.archive_codec));
    how = L"Makes old recordings much smaller";
    for (auto& a : r.archive) if (tested_ && a.codec == cfg_.archive_codec) how = L"An hour shrinks in " + widen(archive_takes(a.speed));
  }
  result_row(1, kBox, L"Shrinking old recordings", shrink, how, why, top);
  const bool low = cfg_.theme == "low";
  if (kThemes) result_row(2, kTree, L"Look", low ? L"Low performance" : L"Forest", low ? L"No moving pictures" : L"All animations on", low ? L"Leaves everything to your game" : L"", top);
  if (tested_) {
    const double need = (cfg_.bitrate_kbps + 3 * cfg_.aac_kbps) / 8000.0;
    result_row(2 + kThemes, kDrive, L"Your drive", r.disk_mb_s > need * kBenchDiskHeadroom ? L"Fast enough" : L"On the slow side", std::format(L"Writes {:.0f} MB a second", r.disk_mb_s),
               std::format(L"recording needs about {:.1f}", need), top);
  }
  const float y = top + 86.f * rows + 30;
  button(B_USE, rect(488, y, 304, 52), L"Use these settings", true);
  link(B_CHANGE, rect(440, y + 62, 400, 24), L"Change something");
}

void SetupWindow::stepper(int id, float y, const char* what, const std::wstring& value, const std::wstring& right, const std::wstring& below, bool first) {
  if (!first) cv_.line({273, y}, {1007, y}, 0xFFFFFF, 0.08f);
  cv_.text(widen(what), rect(302, y + 18, 300, 21), 14.5f, kQuiet);
  cv_.text(right, rect(302, y + 40, 330, 23), 15.5f, 0xE3E1EE);
  cv_.text(below, rect(302, y + 62, 330, 21), 14.5f, kQuiet);
  auto arrow = [&](int b, float x, bool left) {
    const float h = std::min(1.f, hot(b));
    const D2D1_RECT_F r = rect(x, y + 26, 48, 48);
    cv_.fill(r, 0xFFFFFF, 0.07f + 0.09f * h, 14);
    cv_.stroke(r, 0xFFFFFF, 0.18f + 0.18f * h, 14);
    const float cx = x + 24 + (left ? 3 : -3), cy = y + 50, d = left ? -6.f : 6.f;
    cv_.line({cx, cy - 6}, {cx + d, cy}, kWhite, 1, 2.2f);
    cv_.line({cx + d, cy}, {cx, cy + 6}, kWhite, 1, 2.2f);
    if (by_keys_ && focus_ == b) cv_.stroke({r.left - 5, r.top - 5, r.right + 5, r.bottom + 5}, 0xFFFFFF, 0.9f, 18, 2);
    cv_.hit(r, b);
    order_.push_back(b);
  };
  arrow(id, 650, true);
  cv_.text(value, rect(702, y + 26, 224, 48), 19, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  arrow(id + 1, 930, false);
}

void SetupWindow::change_page() {
  const float top = kThemes ? 250 : 300, h = kThemes ? 302 : 202;
  title(L"Change what you like", top - 122, 50);
  sub(L"You can change it again any time in Settings.", top - 56, 19);
  panel(rect(272, top, 736, h));
  const auto* t = matching_template(cfg_);
  std::wstring fits;
  if (tested_ && t) {
    for (auto& s : bench_.result.steps)
      if (s.template_id == t->id) fits = judge(s, bench_.result.disk_mb_s) == BenchVerdict::Pass ? L"Smooth on this PC" : L"Too much for this PC in the test";
    if (t->id == bench_.result.template_id) fits = L"Our pick for this PC";
  }
  stepper(P_QUALITY, top + 1, "Recording quality", t ? widen(t->name) : L"Your own", said_quality(cfg_) + std::format(L", {:.1f} GB an hour", hour_gb(cfg_)), fits, true);
  int k = 0;
  for (int i = 1; i < (int)std::size(kShrinks); ++i) if (cfg_.archive_enabled && cfg_.archive_codec == kShrinks[i].id) k = i;
  std::wstring note;
  if (tested_ && k) {
    for (auto& a : bench_.result.archive)
      if (a.codec == kShrinks[k].id) {
        const auto v = judge(a);
        note = v == ArchiveVerdict::Pass ? L"An hour shrinks in " + widen(archive_takes(a.speed)) : v == ArchiveVerdict::TooSlow ? L"Very slow on this PC"
               : v == ArchiveVerdict::CantPlay ? L"Windows can\u2019t play it here yet" : L"Doesn\u2019t work on this PC";
      }
  }
  stepper(P_SHRINK, top + 101, "Shrinking old recordings", kShrinks[k].name, kShrinks[k].note, note, false);
  const bool low = cfg_.theme == "low";
  if (kThemes) stepper(P_LOOK, top + 201, "Look", low ? L"Low performance" : L"Forest", low ? L"No moving pictures" : L"All animations on", low ? L"Leaves everything to your game" : L"", false);
  button(B_NEXT, rect(528, top + h + 36, 224, 52), L"Next", true);
}

void SetupWindow::choice(int id, float y, float h, bool on, const std::wstring& name, const std::wstring& note, const std::wstring& right) {
  const float lit = std::min(1.f, hot(id));
  const D2D1_RECT_F r = rect(284, y, 712, h);
  if (on) cv_.fill(r, 0xFFFFFF, 0.09f, 14);
  else if (lit > 0) cv_.fill(r, 0xFFFFFF, 0.05f * lit, 14);
  const D2D1_POINT_2F c{314, y + h / 2};
  if (on) {
    cv_.hgrad({c.x - 10, c.y - 10, c.x + 10, c.y + 10}, kCyan, kViolet, 1, 10);
    cv_.circle(c, 4, 0xFFFFFF);
  } else {
    cv_.stroke({c.x - 10, c.y - 10, c.x + 10, c.y + 10}, 0xFFFFFF, 0.4f + 0.3f * lit, 10, 2);
  }
  const float rw = right.empty() ? 0 : 240;
  if (note.empty()) {
    cv_.text(name, {342, y, r.right - 24 - rw, y + h}, 18, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  } else {
    cv_.text(name, {342, y + h / 2 - 24, r.right - 24 - rw, y + h / 2 + 1}, 18, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(note, {342, y + h / 2 + 1, r.right - 24 - rw, y + h / 2 + 22}, 14.5f, kQuiet);
  }
  cv_.text(right, {r.right - 24 - rw, y, r.right - 24, y + h}, 15, kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  if (by_keys_ && focus_ == id) cv_.stroke(r, 0xFFFFFF, 0.9f, 14, 2);
  cv_.hit(r, id);
  order_.push_back(id);
}

void SetupWindow::quality_page() {
  title(L"Pick your video quality", 112, 50);
  sub(L"Higher looks better, but asks more of your PC and your drive.", 178, 19);
  const auto& qs = quality_templates();
  const float h = 68;
  panel(rect(272, 232, 736, h * qs.size() + 24));
  for (int i = 0; i < (int)qs.size(); ++i) {
    Config c = cfg_;
    apply_template(c, qs[i]);
    choice(C_QUALITY + i, 244 + h * i, h, matching_template(cfg_) == &qs[i], widen(qs[i].name), said_quality(c), std::format(L"about {:.1f} GB an hour", hour_gb(c)));
  }
  button(B_NEXT, rect(528, 232 + h * qs.size() + 24 + 26, 224, 52), L"Next", true);
}

void SetupWindow::old_page() {
  const float top = kThemes ? 200 : 276;
  title(L"What about old recordings?", top - 118, 50);
  sub(L"We can shrink them at night, when nobody\u2019s at the PC.", top - 52, 19);
  panel(rect(272, top, 736, 58 * 4 + 20));
  for (int i = 0; i < 4; ++i) {
    const bool on = i == 0 ? !cfg_.archive_enabled : cfg_.archive_enabled && cfg_.archive_codec == kShrinks[i].id;
    choice(C_SHRINK + i, top + 10 + 58.f * i, 58, on, i == 0 ? L"Leave them alone" : std::wstring(L"Shrink to ") + kShrinks[i].name, kShrinks[i].note, L"");
  }
  if (kThemes) {
    panel(rect(272, 468, 736, 58 * 2 + 20));
    choice(C_LOOK, 478, 58, cfg_.theme != "low", L"Forest", L"The app looks like this place, with moving pictures and sound", L"");
    choice(C_LOOK + 1, 536, 58, cfg_.theme == "low", L"Low performance", L"No moving pictures, everything goes to your game", L"");
  }
  button(B_NEXT, rect(528, kThemes ? 626 : top + 278, 224, 52), L"Next", true);
}

void SetupWindow::folders_page() {
  title(L"Where should recordings go?", 128, 50);
  sub(cfg_.archive_enabled ? L"New recordings land in the first folder. Older ones are shrunk and move to the second."
                           : L"New recordings land in the first folder. Older ones move to the second.", 194, 19);
  auto card = [&](float y, const wchar_t* what, const std::wstring& dir, const wchar_t* tag, int id) {
    panel(rect(272, y, 736, 134));
    cv_.text(what, rect(302, y + 24, 300, 21), 14.5f, kQuiet);
    const std::wstring p = short_path(dir);
    const float tw = tag ? cv_.text_width(tag, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 18 : 0, room = 540 - (tag ? tw + 12 : 0);
    const float w = std::min(room, cv_.text_width(p, 19, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 2);
    cv_.text(p, rect(302, y + 48, w, 27), 19, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (tag) {
      cv_.fill(rect(302 + w + 10, y + 51, tw, 22), 0x22D3EE, 0.13f, 7);
      cv_.text(tag, rect(302 + w + 10, y + 50, tw, 22), 12.5f, 0x7DE7F7, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    const std::wstring root = w_root(dir);
    cv_.text((root.empty() ? L"Network folder" : root.substr(0, 2) + L" drive") + std::wstring(L", ") + widen(space_text(free_gb(dir))) + L" free", rect(302, y + 79, 540, 22), 15.5f,
             kSoft);
    button(id, rect(860, y + 43, 120, 48), L"Change", false, true, 16);
  };
  double most = 0;
  for (auto& d : drives_) most = std::max(most, d.free_gb);
  const bool fast = tested_ && bench_.result.disk_mb_s >= 200 && w_root(main_dir_) == w_root(paths::recordings(cfg_).wstring());
  const bool room = drives_.size() > 1 && !one_drive_ && free_gb(arch_dir_) >= most - 1;
  card(250, L"Main recordings", main_dir_, fast ? L"Fast drive" : nullptr, B_MAIN_DIR);
  cv_.line({640, 396}, {640, 415}, kWhite, 1, 2.4f);
  cv_.line({633, 408.5f}, {640, 415.5f}, kWhite, 1, 2.4f);
  cv_.line({647, 408.5f}, {640, 415.5f}, kWhite, 1, 2.4f);
  card(428, L"Archive", arch_dir_, room ? L"Most space" : nullptr, B_ARCH_DIR);
  if (!folder_error_.empty()) sub(folder_error_, 570, 15.5f, 0xFCD34D);
  button(B_NEXT, rect(528, 602, 224, 52), L"Next", true);
}

void SetupWindow::space_page() {
  title(L"How much space can we use?", 118, 50);
  sub(L"When it\u2019s full, the oldest recordings make room. Ones you keep are never removed.", 184, 19);
  auto card = [&](float y, const std::wstring& what, int gb, double all, double each, bool shrunk, int id) {
    panel(rect(272, y, 736, 162));
    cv_.text(what, rect(302, y + 22, 420, 21), 14.5f, kQuiet);
    cv_.text(widen(space_text(gb)), rect(302, y + 44, 300, 36), 26, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(widen(hours_text(gb, each, shrunk)), rect(600, y + 46, 378, 26), 17, 0xE3E1EE, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    slider(id, 302, y + 98, 676, slider_pos(gb, all));
    cv_.text(L"5 GB", rect(302, y + 127, 200, 20), 13.5f, kQuiet);
    cv_.text(widen(space_text(all)) + (one_drive_ ? L" free for both" : L" free"), rect(678, y + 127, 300, 20), 13.5f, kQuiet, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  };
  auto on = [](const std::wstring& dir) { const auto r = w_root(dir); return r.empty() ? std::wstring(L" on the network") : L" on " + r.substr(0, 2); };
  card(238, L"Main recordings" + on(main_dir_), cfg_.storage_cap_gb, main_free_, hour_gb(cfg_), false, S_MAIN);
  card(418, L"Archive" + on(arch_dir_), cfg_.archive_cap_gb, arch_free_, hour_gb_archived(cfg_), cfg_.archive_enabled, S_ARCH);
  button(B_NEXT, rect(528, 608, 224, 52), L"Next", true);
}

void SetupWindow::start_page() {
  title(L"Start with your PC?", 196, 50);
  sub(L"Then no game is missed, even when you forget about us.", 266, 19);
  panel(rect(352, 326, 576, 176));
  const wchar_t* rows[] = {L"Opens quietly in the tray, no window", L"Only records when a game starts", L"Change it any time in Settings"};
  const char* icons[] = {kTray, kRing, kKnobs};
  for (int i = 0; i < 3; ++i) {
    const float y = 327 + 58.f * i;
    if (i) cv_.line({353, y}, {927, y}, 0xFFFFFF, 0.08f);
    icon(icons[i], 382, y + 18, 22, 2, i == 1);
    cv_.text(rows[i], rect(422, y, 480, 57), 16.5f, kWhite, 1, DWRITE_FONT_WEIGHT_MEDIUM);
  }
  button(B_YES, rect(352, 528, 280, 52), L"Yes, start with my PC", true);
  button(B_NO, rect(648, 528, 280, 52), L"No, I\u2019ll open it myself", false);
}

void SetupWindow::crew_page() {
  if (!crew_name_.empty()) {
    title(L"You\u2019re in " + crew_name_, 52, 58);
    sub(L"Your crew is already connected on this PC.", 128, 20.5f);
    button(B_YES, rect(511, 618, 258, 56), L"Open Lobby Tapes", true, true, 18);
    return;
  }
  title(L"Want to join a crew?", 52, 58);
  sub(L"Watch the same match from every friend\u2019s view.", 128, 20.5f);
  button(B_YES, rect(374, 618, 258, 56), L"Yes, join a crew", true, true, 18);
  button(B_NO, rect(648, 618, 258, 56), L"Not now", false, true, 18);
}

void SetupWindow::invite_page() {
  title(L"Got an invite?", 142, 50);
  sub(L"A friend in the crew can send you one.", 208, 19);
  panel(rect(800, 262, 440, 128), 0x0E0B0C, 0.80f);
  cv_.text(L"Your invite", rect(830, 278, 300, 22), 14.5f, 0xBDB9CC, 1, DWRITE_FONT_WEIGHT_MEDIUM);
  const float a = found_from_ >= 0 ? (float)ss((now() - found_from_) / 0.4) : 0;
  {
    // Never locked while we ask: someone may want to paste another one.
    const bool was = std::exchange(busy_, false);
    field(F_INVITE, rect(828, 308, 384, 58), L"Paste it here", false, a >= 1, 2000);
    busy_ = was;
  }
  if (a > 0) {
    const float d = (1 - a) * 10, y = 406 + d;
    cv_.fill(rect(800, y, 440, 116), 0x0E0B0C, 0.80f * a, 22);
    cv_.stroke(rect(800, y, 440, 116), 0xFFFFFF, 0.13f * a, 22);
    const bool owner = info_.kind == "setup", device = info_.kind == "device";
    std::wstring who;
    if (owner) who = L"You\u2019ll be its owner";
    else if (device) who = L"Welcome back, " + widen(info_.name);
    else if (info_.members.empty()) who = L"You\u2019re the first one here";
    else for (size_t i = 0; i < info_.members.size(); ++i) who += (i ? L", " : L"") + widen(info_.members[i]);
    const float fw = owner || device || info_.members.empty() ? 0 : 46 * 0.82f * (std::min<size_t>(info_.members.size(), 4) - 1) + 46 + 16;
    cv_.text(info_.crew.empty() ? L"A new crew" : widen(info_.crew), rect(828, y + 21, 384 - fw, 32), 23, kWhite, a, DWRITE_FONT_WEIGHT_BOLD);
    cv_.text(who, rect(828, y + 57, 384 - fw, 24), 15.5f, 0xD5D1E0, a);
    if (fw > 0 && a > 0.5f) faces({info_.members.begin(), info_.members.begin() + std::min<size_t>(info_.members.size(), 4)}, 1212, y + 35, 46, false, false);
  } else if (busy_) {
    sub(L"Looking for the crew\u2026", 408, 15.5f, 0xE3E1EE);
  } else if (!error_.empty()) {
    const float h = cv_.para_height(error_, 384, 15);
    panel(rect(800, 406, 440, h + 32), 0x0E0B0C, 0.80f);
    cv_.para(error_, rect(828, 420, 384, h + 6), 15, 0xFCD34D);
  }
  button(B_NEXT, rect(800, 542, 440, 56), L"Next", true, invite_ok_, 18);
  link(B_LATER, rect(800, 614, 440, 24), L"I don\u2019t have one yet");
}

void SetupWindow::account_page() {
  const bool owner = info_.kind == "setup", device = info_.kind == "device", ask_crew = owner && info_.crew.empty();
  const std::wstring crew = widen(info_.crew);
  title(device ? L"Welcome back" : L"Who are you?", ask_crew ? 40 : 112, 50);
  sub(device ? L"Type the password you use for " + crew + L"." : crew.empty() ? L"This is how your crew will see you." : L"This is how " + crew + L" will see you.", ask_crew ? 106 : 178, 19);
  float y = ask_crew ? 150 : 230;
  const float h = (device ? 128 : 250 + (ask_crew ? 100 : 0)) + 100;
  panel(rect(800, y, 440, h), 0x0E0B0C, 0.80f);
  auto label = [&](const wchar_t* s, float at) { cv_.text(s, rect(830, at, 300, 22), 14.5f, 0xBDB9CC, 1, DWRITE_FONT_WEIGHT_MEDIUM); };
  if (ask_crew) {
    label(L"Crew name", y + 16);
    field(F_CREW, rect(828, y + 44, 384, 58), L"Night Owls", false, false, 40);
    y += 100;
  }
  if (!device) {
    label(L"Name", y + 16);
    field(F_NAME, rect(828, y + 44, 384, 58), L"Your name", false, false, 24);
    const std::string typed = trim(narrow(boxes_[F_NAME].text));
    if (typed.empty()) {
      cv_.text(L"This is what the crew sees", rect(830, y + 108, 380, 22), 14.5f, 0xBDB9CC);
    } else {
      cv_.text(L"You sign in as ", rect(830, y + 108, 200, 22), 14.5f, 0xBDB9CC);
      const float w = cv_.text_width(L"You sign in as ", 14.5f);
      cv_.text(widen(username_from(typed, taken_)), rect(830 + w, y + 108, 380 - w, 22), 14.5f, 0xEDEAF5, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    }
    y += 128;
  }
  label(L"Password", y + 16);
  field(F_PASS, rect(828, y + 44, 384, 58), device ? L"Your password" : L"At least 8 characters", true, false, 200);
  y += 122;
  cv_.line({801, y}, {1239, y}, 0xFFFFFF, 0.09f);
  cv_.text(L"Share my games with the crew", rect(830, y + 18, 310, 26), 16, kWhite, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(L"A small copy after each game", rect(830, y + 45, 310, 22), 14.5f, 0xBDB9CC);
  const D2D1_RECT_F tg = rect(1160, y + 28, 52, 30);
  if (cfg_.share_games) cv_.hgrad(tg, kCyan, kViolet, 1, 15);
  else cv_.fill(tg, 0xFFFFFF, 0.2f + 0.1f * std::min(1.f, hot(B_SHARE)), 15);
  cv_.circle({cfg_.share_games ? tg.right - 15 : tg.left + 15, tg.top + 15}, 11, 0xFFFFFF);
  if (by_keys_ && focus_ == B_SHARE) cv_.stroke({tg.left - 5, tg.top - 5, tg.right + 5, tg.bottom + 5}, 0xFFFFFF, 0.9f, 20, 2);
  cv_.hit({830, y + 10, 1220, y + 76}, B_SHARE);
  order_.push_back(B_SHARE);
  y += 100;
  if (!error_.empty()) {
    const float eh = cv_.para_height(error_, 400, 15);
    panel(rect(800, y, 440, eh + 22), 0x0E0B0C, 0.86f);
    cv_.para(error_, rect(826, y + 9, 400, eh + 6), 15, 0xFCD34D);
    y += eh + 32;
  } else {
    y += 12;
  }
  const bool full = !boxes_[F_PASS].text.empty() && (device || !trim(narrow(boxes_[F_NAME].text)).empty());
  button(B_NEXT, rect(800, y, 440, 56), busy_ ? L"One moment\u2026" : owner ? L"Create the crew" : device ? L"Connect this PC" : crew.size() > 22 ? L"Join the crew" : L"Join " + crew, true,
         full && !busy_, 18);
}

void SetupWindow::in_page() {
  if (joined_) {
    title(L"You\u2019re in", 92, 64);
    sub(info_.kind == "setup" ? L"Send your friends the invite from your Crew page." : widen(info_.crew) + L" can see you now.", 174, 21);
    std::vector<std::string> all;
    if (info_.kind != "device") all.assign(info_.members.begin(), info_.members.begin() + std::min<size_t>(info_.members.size(), 5));
    all.push_back(info_.name);
    faces(all, 0, 226, 58, true, true);
    button(B_NEXT, rect(510, 314, 260, 56), L"Open Lobby Tapes", true, true, 18);
  } else {
    title(L"You\u2019re all set", 92, 64);
    sub(L"Start a game and we\u2019ll take it from here. Join a crew any time from the Crew page.", 174, 20);
    button(B_NEXT, rect(510, 236, 260, 56), L"Open Lobby Tapes", true, true, 18);
  }
}

// ---------------------------------------------------------------- pictures of it

bool SetupWindow::shoot(Page p, const fs::path& png, const Config& cfg, const BenchView& bench, const JoinInfo& info) {
  if (!open()) show(cfg);
  if (!stage_.ok()) return false;
  tick_on_ = false;  // from here on we draw when we want to
  if (ticks_.joinable()) ticks_.join();
  cfg_ = cfg;
  bench_ = bench;
  tested_ = bench.state == BenchView::Done && !bench.result.template_id.empty();
  if (tested_) apply_recommended(cfg_, bench.result, true);
  info_ = info;
  invite_ok_ = p == Page::Invite && !info.kind.empty();
  joined_ = p == Page::In && !info.kind.empty();
  if (p == Page::Invite) boxes_[F_INVITE].set(L"friends.example.net/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV");
  if (p == Page::Account) { boxes_[F_NAME].set(L"Nova"); boxes_[F_PASS].set(L"correct horse"); }
  set_page(p);
  old_from_ = -1;
  walk_.clear();
  found_from_ = invite_ok_ ? now() - 5 : -1;
  if (film_on_) film_.stand(p == Page::Welcome ? "logo" : "stop" + std::to_string(stop_of(p)), 0);
  opened_ = now() - 60;
  for (const double until = now() + 8; film_on_ && now() < until; Sleep(15))  // its first picture
    if (film_.tick(now()) && !film_.waiting() && film_.arrived()) break;
  Sleep(60);
  film_.tick(now());
  page_from_ = now() - 5;
  dirty_ = moved_ = true;
  std::error_code ec;
  fs::remove(png, ec);
  paint(png);
  return stage_.complete() && fs::exists(png, ec);
}

bool SetupWindow::shoot_walk(Page from, Page to, double at, const fs::path& png) {
  if (!stage_.ok() || !film_on_) return false;
  set_page(from);
  old_from_ = -1;
  walk_.clear();
  leaving_ = -1;
  page_from_ = now() - 5;
  film_.stand(from == Page::Welcome ? "logo" : "stop" + std::to_string(stop_of(from)), 0);
  opened_ = now() - 60;
  prepare_ahead();
  for (const double until = now() + 3; now() < until; Sleep(8)) { film_.tick(now()); }
  dirty_ = true;
  paint();
  last_ = now();
  go(to);
  for (const double until = now() + at + 8; now() < until; Sleep(5)) {
    frame();
    if (walk_.empty() || film_.walk_time() >= at) break;
  }
  std::error_code ec;
  fs::remove(png, ec);
  paint(png);
  return stage_.complete() && fs::exists(png, ec);
}

bool SetupWindow::click_through(const Config& cfg, const std::vector<Press>& presses, std::string* said) {
  static const std::map<std::string, int> ids = {{"recommended", B_REC}, {"custom", B_CUSTOM}, {"yes", B_YES}, {"no", B_NO}, {"use", B_USE}, {"next", B_NEXT},
                                                 {"later", B_LATER}, {"back", B_BACK}, {"dragon", C_QUALITY + 2}, {"scuttle", C_QUALITY + 1}, {"h265", C_SHRINK + 1}, {"low", C_LOOK + 1}};
  auto pump = [&] {
    for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) { TranslateMessage(&m); DispatchMessageW(&m); }
    Sleep(2);
  };
  auto at_rest = [&] { return walk_.empty() && page_from_ >= 0 && now() > page_from_ + page_fade_ + 0.1 && now() > opened_ + (page_ == Page::Welcome ? 4.5 : 0); };
  show(cfg);
  if (!stage_.ok()) { *said = "no window"; return false; }
  int n = 0;
  for (auto& p : presses) {
    ++n;
    const double from = now();
    while (now() < from + 25 && !(page_ == p.on && at_rest())) pump();
    const int id = ids.at(p.button);
    const auto h = std::find_if(cv_.hits().begin(), cv_.hits().end(), [&](auto& x) { return x.id == id; });
    if (page_ != p.on || !at_rest() || h == cv_.hits().end()) {
      *said = std::format("step {} (\"{}\"): page {} {} after {:.1f} s{}", n, p.button, (int)page_, page_ == p.on ? "isn't there yet" : "is the wrong one", now() - from, h == cv_.hits().end() ? ", without that button" : "");
      finish(false);
      pump();
      return false;
    }
    log_info("click-through: page {} was there after {:.1f} s", (int)page_, now() - from);
    const float k = stage_.scale();
    const LPARAM where = MAKELPARAM((int)(((h->r.left + h->r.right) / 2 * at_.s + at_.x) * k), (int)(((h->r.top + h->r.bottom) / 2 * at_.s + at_.y) * k));
    PostMessageW(hwnd_, WM_MOUSEMOVE, 0, where);
    PostMessageW(hwnd_, WM_LBUTTONDOWN, MK_LBUTTON, where);
    PostMessageW(hwnd_, WM_LBUTTONUP, 0, where);
    for (const double until = now() + 0.15; now() < until;) pump();
  }
  for (const double until = now() + 20; now() < until && (!finished_ || open());) pump();
  if (!stage_.complete()) { *said = "not everything could be drawn, see the log"; return false; }
  if (!finished_ || open()) { *said = std::format("it didn't end: still on page {}", (int)page_); finish(false); pump(); return false; }
  return true;
}

}  // namespace gl::ui
