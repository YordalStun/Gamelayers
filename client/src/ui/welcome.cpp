#include "ui/welcome.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <format>
#include "../guard.h"
#include "../paths.h"
#include "gl/log.h"
#include "gl/util.h"
#include "ui/gfx.h"
#include "ui/settings.h"

namespace gl::ui {
namespace {

enum { H_NEXT = 1, H_BACK, H_SKIP, H_TOGGLE, H_FOLDER, H_CONNECT, H_DOT };
enum { T_START, T_OTHER, T_BADGE, T_SOUND };
constexpr int kSteps = 3;

}  // namespace

void WelcomeWindow::create(HINSTANCE inst, const std::wstring& build) {
  inst_ = inst;
  build_ = build;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"GameLayersWelcome";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = make_app_icon(32);
  wc.hIconSm = make_app_icon(16);
  RegisterClassExW(&wc);
  // Fixed size, centred: this is a short walkthrough, not a workspace.
  const UINT dpi = GetDpiForSystem();
  const int w = MulDiv(860, dpi, 96), h = MulDiv(620, dpi, 96);
  const int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
  hwnd_ = CreateWindowExW(0, L"GameLayersWelcome", L"Welcome to Game Layers", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                          x, y, w, h, nullptr, nullptr, inst, this);
}

void WelcomeWindow::show(const Config& cfg, int step) {
  cfg_ = cfg;
  cfg_.start_with_windows = true;  // suggested: recording only works while Game Layers runs
  step_ = std::clamp(step, 0, kSteps - 1);
  finished_ = false;
  ShowWindow(hwnd_, SW_SHOW);
  SetForegroundWindow(hwnd_);
  InvalidateRect(hwnd_, nullptr, FALSE);
  UpdateWindow(hwnd_);
}

void WelcomeWindow::set_server_text(const std::wstring& s, bool configured) {
  server_text_ = s;
  server_configured_ = configured;
  if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

float WelcomeWindow::dip(int px) const { return px * 96.f / (float)GetDpiForWindow(hwnd_); }

LRESULT CALLBACK WelcomeWindow::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<WelcomeWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<WelcomeWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("welcome window", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT WelcomeWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_CREATE: {
      BOOL dark = TRUE;
      DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof dark);
      COLORREF cap = RGB(0x0D, 0x0B, 0x1C);
      DwmSetWindowAttribute(hwnd_, 35, &cap, sizeof cap);
      return 0;
    }
    case WM_SIZE: cv_.resize(LOWORD(lp), HIWORD(lp)); InvalidateRect(hwnd_, nullptr, FALSE); return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: finish(); return 0;
    case WM_MOUSEMOVE: {
      if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        tracking_ = true;
      }
      const auto* h = cv_.hit_at(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
      const int id = h ? h->id : 0, arg = h ? h->arg : 0;
      SetCursor(LoadCursorW(nullptr, id ? IDC_HAND : IDC_ARROW));
      if (id != hover_id_ || arg != hover_arg_) {
        hover_id_ = id;
        hover_arg_ = arg;
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_ = false;
      hover_id_ = hover_arg_ = 0;
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, hover_id_ ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_LBUTTONUP: click(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))); return 0;
    case WM_KEYDOWN:
      if (wp == VK_RETURN || wp == VK_RIGHT) {
        if (step_ < kSteps - 1) ++step_;
        else finish();
      }
      else if ((wp == VK_LEFT || wp == VK_BACK) && step_ > 0) --step_;
      else if (wp == VK_ESCAPE) finish();
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

void WelcomeWindow::finish() {
  ShowWindow(hwnd_, SW_HIDE);
  if (finished_) return;
  finished_ = true;
  cfg_.welcome_done = true;
  std::string err;
  if (!set_start_with_windows(cfg_.start_with_windows, &err)) log_warn("start with Windows: {}", err);
  log_info("welcome finished (start with Windows {}, other games {})", cfg_.start_with_windows, cfg_.record_other_games);
  if (on_finish) on_finish(cfg_);
}

void WelcomeWindow::click(float x, float y) {
  const auto* h = cv_.hit_at(x, y);
  if (!h) return;
  switch (h->id) {
    case H_NEXT:
      if (step_ < kSteps - 1) ++step_;
      else finish();
      break;
    case H_BACK: if (step_ > 0) --step_; break;
    case H_SKIP: finish(); break;
    case H_DOT: step_ = h->arg; break;
    case H_TOGGLE:
      switch (h->arg) {
        case T_START: cfg_.start_with_windows = !cfg_.start_with_windows; break;
        case T_OTHER: cfg_.record_other_games = !cfg_.record_other_games; break;
        case T_BADGE: cfg_.badge_enabled = !cfg_.badge_enabled; break;
        case T_SOUND: cfg_.badge_sound = !cfg_.badge_sound; break;
      }
      break;
    case H_FOLDER: {
      auto f = choose_folder(hwnd_, paths::recordings(cfg_).wstring());
      if (!f.empty()) cfg_.recordings_dir = narrow(f);
      break;
    }
    case H_CONNECT:
      finish();
      if (on_connect) on_connect();
      return;
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void WelcomeWindow::paint() {
  if (!cv_.begin(hwnd_)) return;
  const float W = cv_.width(), H = cv_.height();
  cv_.clear(kNight);
  // A soft band of the logo colours across the top.
  cv_.hgrad({0, 0, W, 4}, kCyan, kViolet, 1);
  const float px = 56, cw = W - 2 * px;
  float y = 40;

  auto button = [&](D2D1_RECT_F r, const std::wstring& t, int id, bool accent) {
    const bool hov = hover_id_ == id;
    if (accent) cv_.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.88f, 20);
    else cv_.fill(r, hov ? kPanel2 : kPanel, 1, 20);
    cv_.stroke(r, 0xFFFFFF, hov ? 0.22f : 0.09f, 20);
    cv_.text(t, r, 14.5f, accent ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(r, id);
  };
  auto feature = [&](UINT32 col, const std::wstring& t, const std::wstring& sub) {
    cv_.circle({px + 12, y + 14}, 7, col);
    cv_.text(t, {px + 34, y, px + cw, y + 28}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.para(sub, {px + 34, y + 28, px + cw, y + 70}, 13.5f, kMuted);
    y += 78;
  };
  auto toggle = [&](int key, const std::wstring& t, const std::wstring& sub, bool on) {
    D2D1_RECT_F row{px, y, px + cw, y + 62};
    const bool hov = hover_id_ == H_TOGGLE && hover_arg_ == key;
    cv_.fill(row, hov ? kPanel2 : kPanel, 1, 12);
    cv_.text(t, {px + 18, y + 8, px + cw - 90, y + 32}, 15, kText);
    cv_.text(sub, {px + 18, y + 32, px + cw - 90, y + 54}, 12.5f, kMuted);
    D2D1_RECT_F sw{px + cw - 68, y + 18, px + cw - 18, y + 44};
    if (on) cv_.hgrad(sw, kCyan, kViolet, 1, 13);
    else cv_.fill(sw, 0xFFFFFF, 0.14f, 13);
    cv_.circle({on ? sw.right - 13 : sw.left + 13, (sw.top + sw.bottom) / 2}, 10, kText);
    cv_.hit(row, H_TOGGLE, key);
    y += 70;
  };

  if (step_ == 0) {
    draw_mark(cv_.rt(), {px - 6, y - 4, px + 58, y + 60});
    cv_.text(L"Welcome to Game Layers", {px + 72, y, px + cw, y + 40}, 28, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
    cv_.text(build_, {px + 74, y + 38, px + cw, y + 58}, 12.5f, kMuted);
    y += 92;
    feature(kCyan, L"Records League of Legends and Counter-Strike 2 by itself",
            L"It starts when a match loads and stops when it ends. Kills, headshots, deaths, objectives, rounds and multikills are marked on the timeline.");
    feature(kViolet, L"Any other game too",
            L"Full-screen games without a game pack are recorded and named for you. Mark moments with " +
                widen(cfg_.hotkey_marker) + L".");
    feature(kPink, L"Highlights, clips and your stats",
            L"Every match gets pictures, a timeline and highlights you can save as clips. Nothing is uploaded unless you join Crew Clips.");
    feature(kGold, L"Light on your PC",
            L"Uses your graphics card\u2019s video encoder. Old matches are compressed overnight, only while the PC is idle.");
  } else if (step_ == 1) {
    cv_.text(L"A few choices", {px, y, px + cw, y + 40}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
    cv_.text(L"All of these are in Settings later.", {px, y + 40, px + cw, y + 62}, 14, kMuted);
    y += 84;
    toggle(T_START, L"Start with Windows", L"Waits quietly in the tray, so no match is missed", cfg_.start_with_windows);
    toggle(T_OTHER, L"Record games without a game pack", L"Full-screen 3D games are recorded; launchers and browsers never are",
           cfg_.record_other_games);
    toggle(T_BADGE, L"Show a badge when a moment is marked", L"A small pill at the top of the screen", cfg_.badge_enabled);
    toggle(T_SOUND, L"Play a chime when a moment is marked", L"Heard even in exclusive fullscreen", cfg_.badge_sound);
    // Folder
    D2D1_RECT_F row{px, y, px + cw, y + 62};
    cv_.fill(row, kPanel, 1, 12);
    cv_.text(L"Recordings go to", {px + 18, y + 8, px + cw - 140, y + 32}, 15, kText);
    cv_.text(paths::recordings(cfg_).wstring() + std::format(L"  \u00b7  up to {} GB, oldest make room", cfg_.storage_cap_gb),
             {px + 18, y + 32, px + cw - 140, y + 54}, 12.5f, kMuted);
    const bool hov = hover_id_ == H_FOLDER;
    D2D1_RECT_F b{px + cw - 120, y + 15, px + cw - 18, y + 47};
    cv_.fill(b, hov ? kPanel2 : kNight, 1, 16);
    cv_.stroke(b, 0xFFFFFF, hov ? 0.22f : 0.1f, 16);
    cv_.text(L"Change\u2026", b, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(b, H_FOLDER);
  } else {
    cv_.text(L"Play with friends?", {px, y, px + cw, y + 40}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
    y += 56;
    cv_.para(L"Crew Clips is a small server one of you runs. When you play the same match, each of you sends a "
             L"720p copy of your view after the game, and everyone can switch between views in sync. You can also ask "
             L"each other for a minute in full quality, and the owner decides.",
             {px, y, px + cw, y + 90}, 14.5f, kText, 0.9f);
    y += 104;
    D2D1_RECT_F box{px, y, px + cw, y + 120};
    cv_.fill(box, kPanel, 1, 14);
    cv_.text(server_configured_ ? L"Connected" : L"Got an invite from a friend?", {px + 20, y + 16, px + cw - 20, y + 40},
             16, server_configured_ ? kGreen : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(server_text_.empty() ? std::wstring(L"It\u2019s one line to paste. You can also do this later, on the Crew page.")
                                  : server_text_,
             {px + 20, y + 42, px + cw - 20, y + 64}, 13, kMuted);
    if (!server_configured_) button({px + 20, y + 72, px + 260, y + 108}, L"Connect with your crew\u2026", H_CONNECT, false);
    y += 136;
    cv_.text(L"No Crew Clips? Everything else works on its own.", {px, y, px + cw, y + 24}, 13.5f, kMuted);
  }

  // Footer: dots, back/skip, next.
  const float fy = H - 76;
  cv_.line({0, fy - 18}, {W, fy - 18}, 0xFFFFFF, 0.06f);
  for (int i = 0; i < kSteps; ++i) {
    const D2D1_POINT_2F c{W / 2 - 20 + i * 20.f, fy + 20};
    cv_.circle(c, i == step_ ? 5.f : 4.f, i == step_ ? kCyan : kMuted, i == step_ ? 1.f : 0.5f);
    cv_.hit({c.x - 8, c.y - 8, c.x + 8, c.y + 8}, H_DOT, i);
  }
  if (step_ > 0) {
    cv_.text(L"\u2039  Back", {px, fy, px + 120, fy + 40}, 14.5f, hover_id_ == H_BACK ? kCyan : kMuted);
    cv_.hit({px, fy, px + 90, fy + 40}, H_BACK);
  } else {
    cv_.text(L"Skip", {px, fy, px + 120, fy + 40}, 14.5f, hover_id_ == H_SKIP ? kCyan : kMuted);
    cv_.hit({px, fy, px + 60, fy + 40}, H_SKIP);
  }
  const std::wstring next = step_ < kSteps - 1 ? L"Next" : L"Open my Library";
  const float nw = cv_.text_width(next, 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 48;
  button({W - px - nw, fy, W - px, fy + 40}, next, H_NEXT, true);
  cv_.end();
}

}  // namespace gl::ui
