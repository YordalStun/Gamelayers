// The Crew view's window, and the pieces every one of its pages is drawn with.
#include "ui/crew_view.h"
#include "ui/ambience.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "../guard.h"
#include "gl/log.h"
#include "gl/util.h"

namespace gl::ui {
using nlohmann::json;

namespace {
constexpr float kNav = 220, kPad = 30;
constexpr UINT_PTR TIMER_TICK = 1, TIMER_TOAST = 2, TIMER_SEND = 3;
COLORREF cr(UINT32 c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

struct NavItem { CrewView::Page page; const wchar_t* name; bool admin; };
const NavItem kNavItems[] = {
    {CrewView::Page::Crew, L"Crew", false},          {CrewView::Page::Clips, L"Clips", false},
    {CrewView::Page::Transfers, L"Transfers", false}, {CrewView::Page::You, L"You", false},
    {CrewView::Page::Overview, L"Overview", true},   {CrewView::Page::People, L"People", true},
    {CrewView::Page::Lan, L"LAN Mode", true},
    {CrewView::Page::Storage, L"Storage", true},     {CrewView::Page::Encoding, L"Encoding", true},
    {CrewView::Page::Address, L"Speed & address", true}, {CrewView::Page::Log, L"Log", true}};
bool admin_page(CrewView::Page p) { return p >= CrewView::Page::Overview; }
}  // namespace

// ---------------------------------------------------------------- words

std::wstring size_words(int64_t b) { return widen(format_bytes((uint64_t)std::max<int64_t>(0, b))); }
std::wstring speed_words(double v) { return v < 1024 ? L"0 KB/s" : widen(format_bytes((uint64_t)v)) + L"/s"; }

std::wstring ago(const std::string& utc) {
  const auto t = parse_utc_iso(utc);
  if (!t) return L"";
  const int64_t min = std::max<int64_t>(0, unix_ms() - *t) / 60000;
  if (min < 1) return L"just now";
  if (min < 60) return std::format(L"{} min ago", min);
  if (min < 24 * 60) return std::format(L"{} h ago", min / 60);
  const int64_t days = min / (24 * 60);
  return days == 1 ? L"yesterday" : std::format(L"{} days ago", days);
}

std::wstring lasting(const std::string& utc) {
  const auto t = parse_utc_iso(utc);
  if (!t) return L"";
  const int64_t min = std::max<int64_t>(0, unix_ms() - *t) / 60000;
  if (min < 1) return L"just started";
  return min < 60 ? std::format(L"for {} min", min) : std::format(L"for {} h {} min", min / 60, min % 60);
}

std::wstring local_day(const std::string& utc, bool with_time) {
  const auto t = parse_utc_iso(utc);
  if (!t) return L"";
  auto local = [](int64_t ms) {
    ULARGE_INTEGER u;
    u.QuadPart = (ULONGLONG)(ms + 11644473600000LL) * 10000;
    FILETIME ft{u.LowPart, u.HighPart};
    SYSTEMTIME a, b;
    FileTimeToSystemTime(&ft, &a);
    SystemTimeToTzSpecificLocalTime(nullptr, &a, &b);
    return b;
  };
  const SYSTEMTIME d = local(*t), now = local(unix_ms()), before = local(unix_ms() - 86'400'000);
  auto same = [](const SYSTEMTIME& a, const SYSTEMTIME& b) { return a.wYear == b.wYear && a.wMonth == b.wMonth && a.wDay == b.wDay; };
  static const wchar_t* mon[] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
  std::wstring day = same(d, now) ? L"Today" : same(d, before) ? L"Yesterday" : std::format(L"{} {}", d.wDay, mon[std::clamp<int>(d.wMonth, 1, 12) - 1]);
  if (d.wYear != now.wYear && !same(d, before)) day += std::format(L" {}", d.wYear);
  return with_time ? std::format(L"{}, {:02}:{:02}", day, d.wHour, d.wMinute) : day;
}

// ---------------------------------------------------------------- window

void CrewView::create(HINSTANCE inst, HWND parent, CrewHub* hub) {
  inst_ = inst;
  hub_ = hub;
  box_brush_ = CreateSolidBrush(cr(kPanel2));
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesCrew";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, L"LobbyTapesCrew", L"Crew", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 100, 100, parent, nullptr, inst, this);
  hub_->on_data([this] { data_changed(); });
}

void CrewView::visible(bool on) {
  if (on == visible_) return;
  visible_ = on;
  if (on) {
    hub_->refresh();
    load_page();
    SetTimer(hwnd_, TIMER_TICK, 500, nullptr);
  } else {
    KillTimer(hwnd_, TIMER_TICK);
    if (!unsent_.empty()) send_settings();
  }
}

void CrewView::open(Page p) { go(p); }

void CrewView::go(Page p) {
  if (admin_page(p) && !hub_->data().is_admin) p = Page::Crew;
  if (!unsent_.empty()) send_settings();
  page_ = p;
  scroll_ = 0;
  asking_ = picking_ = false;
  form_error_.clear();
  form_bad_.clear();
  drop_boxes();
  if (visible_) load_page();
  redraw();
}

void CrewView::data_changed() {
  const auto& d = hub_->data();
  if (admin_page(page_) && d.ok && !d.is_admin) go(Page::Crew);
  redraw();
}

// Twice a second while you're looking: moves the progress bars, and asks the server again when it's time.
void CrewView::tick() {
  const int64_t now = steady_ms();
  static int64_t last_crew = 0;
  if (now - last_crew > 15'000) {
    last_crew = now;
    hub_->refresh();
  }
  const int64_t every = page_ == Page::Overview || page_ == Page::Encoding || page_ == Page::Lan ? 3000 : 20'000;
  if (admin_page(page_) && now - last_load_ > every && unsent_.empty()) load_page();
  if (const uint64_t v = hub_->transfers().version(); v != seen_transfers_) {
    seen_transfers_ = v;
    redraw();
  }
}

float CrewView::dip(int px) const { return px * 96.f / (float)GetDpiForWindow(hwnd_); }

LRESULT CALLBACK CrewView::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<CrewView*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<CrewView*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("crew view", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT CrewView::handle(UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_SIZE:
      cv_.resize(LOWORD(lp), HIWORD(lp));
      redraw();
      return 0;
    case WM_DRAW_ON: {
      auto& on = *reinterpret_cast<Canvas*>(lp);
      std::swap(cv_, on);
      paint();
      std::swap(cv_, on);
      return 0;
    }
    case WM_PAINT: {
      if (cv_.painted_picture()) return 0;
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      place_boxes();
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT:
      SetTextColor((HDC)wp, box_text());
      SetBkColor((HDC)wp, box_colour());
      return (LRESULT)box_brush();
    case WM_COMMAND:
      if (HIWORD(wp) == EN_CHANGE && !form_bad_.empty()) { form_bad_.clear(); redraw(); }  // fixing it
      if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) redraw();
      return 0;
    case WM_TIMER:
      if (wp == TIMER_TICK) tick();
      if (wp == TIMER_TOAST) { KillTimer(hwnd_, TIMER_TOAST); toast_.clear(); redraw(); }
      if (wp == TIMER_SEND) send_settings();
      return 0;
    case WM_MOUSEMOVE: {
      mouse_x_ = dip(GET_X_LPARAM(lp));
      mouse_y_ = dip(GET_Y_LPARAM(lp));
      if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        tracking_ = true;
      }
      const auto* h = cv_.hit_at(mouse_x_, mouse_y_);
      const int arg = h ? h->arg : -1;
      SetCursor(LoadCursorW(nullptr, arg >= 0 ? IDC_HAND : IDC_ARROW));
      if (arg >= 0 && arg != hover_arg_) ambience().tick();
      if (arg != hover_arg_) { hover_arg_ = arg; redraw(); }
      return 0;
    }
    case WM_MOUSELEAVE:
      tracking_ = false;
      mouse_x_ = mouse_y_ = -1;
      hover_arg_ = -1;
      redraw();
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && (HWND)wp == hwnd_) {
        SetCursor(LoadCursorW(nullptr, hover_arg_ >= 0 ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN: SetFocus(hwnd_); return 0;
    case WM_LBUTTONUP: {
      const auto* h = cv_.hit_at(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
      if (h) ambience().tap();
      if (h && h->arg >= 0 && h->arg < (int)clicks_.size()) {
        const Click f = clicks_[h->arg];  // a copy: the click may redraw the page, and the list with it
        if (f) f();
        redraw();
      }
      return 0;
    }
    case WM_MOUSEWHEEL: {
      if (overlay_) return 0;
      const float d = -GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 90.f;
      scroll_ = std::clamp(scroll_ + d, 0.f, std::max(0.f, content_h_ - cv_.height()));
      redraw();
      return 0;
    }
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE && overlay_) overlay_.reset();
      else if (wp == VK_ESCAPE && (asking_ || picking_)) asking_ = picking_ = false, drop_boxes();
      else if (wp == VK_RETURN && enter_) { const Click f = enter_; f(); }
      else return SendMessageW(GetParent(hwnd_), m, wp, lp);
      redraw();
      return 0;
    case WM_DESTROY:
      if (font_) DeleteObject(font_);
      DeleteObject(box_brush_);
      font_ = nullptr;
      box_brush_ = nullptr;
      return 0;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

// ---------------------------------------------------------------- painting

void CrewView::paint() {
  if (!cv_.begin(hwnd_)) return;
  cv_.clear(kNight);
  clicks_.clear();
  enter_ = nullptr;
  for (auto& [id, b] : boxes_) b.seen = false;
  overlay_now_ = overlay_ != nullptr;

  const auto& d = hub_->data();
  const float W = cv_.width();
  const bool inside_crew = d.configured && d.signed_in && !d.must_change_password && !replacing_;
  if (!inside_crew) {
    w_ = std::min(W - 2 * kPad, 860.f);
    x_ = (W - w_) / 2;
    y_ = 34 - scroll_;
    if (!d.configured || replacing_) join_ == Join::Choose ? paint_connect() : paint_join();
    else if (!d.signed_in) paint_sign_in();
    else paint_new_password();
  } else {
    x_ = kNav + kPad;
    w_ = std::min(W - x_ - kPad, 1040.f);
    y_ = 28 - scroll_;
    if (!d.error.empty() && !d.ok) {
      const std::wstring t = L"Can\u2019t reach the crew right now: " + widen(d.error);
      D2D1_RECT_F r = card(x_, y_, w_, 46, kGold);
      cv_.text(t, {r.left + 18, r.top, r.right - 120, r.bottom}, 13.5f, kText);
      button(r.right - 12, r.top + 8, hub_->refreshing() ? L"Trying\u2026" : L"Try again", Look::Plain, [this] { hub_->refresh(); }, true);
      y_ += 64;
    }
    switch (page_) {
      case Page::Crew: asking_ ? paint_ask() : paint_crew(); break;
      case Page::Clips: picking_ ? paint_pick() : asking_ ? paint_ask() : paint_clips(); break;
      case Page::Transfers: paint_transfers(); break;
      case Page::You: paint_you(); break;
      case Page::Overview: paint_overview(); break;
      case Page::People: paint_people(); break;
      case Page::Lan: paint_lan(); break;
      case Page::Storage: paint_storage(); break;
      case Page::Encoding: paint_encoding(); break;
      case Page::Address: paint_address(); break;
      case Page::Log: paint_log(); break;
    }
  }
  content_h_ = y_ + scroll_ + 34;
  if (const float most = std::max(0.f, content_h_ - cv_.height()); scroll_ > most) {
    scroll_ = most;
    redraw();
  }
  if (inside_crew) paint_nav();
  if (overlay_) paint_overlay();
  if (!toast_.empty()) {
    const float tw = std::min(cv_.text_width(toast_, 14) + 40, W - 40), H = cv_.height();
    D2D1_RECT_F r{(W - tw) / 2, H - 64, (W + tw) / 2, H - 24};
    cv_.fill(r, kPanel2, 0.98f, 20);
    cv_.stroke(r, kCyan, 0.5f, 20);
    cv_.text(toast_, {r.left + 14, r.top, r.right - 14, r.bottom}, 14, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  cv_.end();
}

void CrewView::paint_nav() {
  const auto& d = hub_->data();
  cv_.fill({0, 0, kNav, cv_.height()}, kPanel);
  float y = 18;
  int waiting = 0;
  for (auto& r : d.requests) waiting += r.needs_me();
  const int moving = hub_->transfers().active();
  bool headed = false;
  for (auto& it : kNavItems) {
    if (it.admin && !d.is_admin) break;
    if (it.admin && !headed) {
      headed = true;
      y += 12;
      cv_.text(L"ADMIN", {28, y, kNav - 10, y + 24}, 12, kCyan, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      y += 30;
    }
    D2D1_RECT_F r{12, y, kNav - 12, y + 36};
    const bool on = page_ == it.page;
    if (on) cv_.fill(r, kPanel2, 1, 8);
    else if (hover(r)) cv_.fill(r, kPanel2, 0.6f, 8);
    if (on) cv_.hgrad({r.left, r.top + 9, r.left + 3, r.bottom - 9}, kCyan, kViolet, 1, 1.5f);
    cv_.text(it.name, {r.left + 16, r.top, r.right - 40, r.bottom}, 14.5f, on ? kText : kMuted);
    const int n = it.page == Page::Clips ? waiting : it.page == Page::Transfers ? moving : 0;
    if (n) {
      D2D1_RECT_F b{r.right - 34, r.top + 8, r.right - 8, r.bottom - 8};
      if (it.page == Page::Clips) cv_.hgrad(b, kCyan, kViolet, 1, 10);
      else cv_.fill(b, 0xFFFFFF, 0.12f, 10);
      cv_.text(std::to_wstring(n), b, 12, it.page == Page::Clips ? kNight : kText, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    act(r, [this, p = it.page] { go(p); });
    y += 40;
  }
}

void CrewView::paint_overlay() {
  const float W = cv_.width(), H = cv_.height();
  overlay_now_ = false;
  cv_.fill({0, 0, W, H}, kNight, 0.8f);
  cv_.hit({0, 0, W, H}, 1, -1);  // nothing underneath can be clicked
  const float w = std::min(620.f, W - 40), tx = (W - w) / 2 + 26, tw = w - 52;
  const float th = cv_.para_height(overlay_->text, tw, 14);
  const float h = 60 + th + 18 + 54 + 60;
  D2D1_RECT_F r{(W - w) / 2, (H - h) / 2, (W + w) / 2, (H + h) / 2};
  cv_.fill(r, kPanel, 1, 16);
  cv_.stroke(r, 0xFFFFFF, 0.12f, 16);
  float y = r.top + 18;
  cv_.text(overlay_->title, {tx, y, tx + tw, y + 30}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 40;
  cv_.para(overlay_->text, {tx, y, tx + tw, y + th + 4}, 14, kMuted);
  y += th + 16;
  D2D1_RECT_F b{tx, y, tx + tw, y + 44};
  cv_.fill(b, kNight, 1, 10);
  cv_.stroke(b, kCyan, 0.45f, 10);
  cv_.text(overlay_->secret, {b.left + 14, b.top, b.right - 14, b.bottom}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 58;
  const float bw = button(tx + tw, y, L"Done", Look::Plain, [this] { overlay_.reset(); }, true);
  button(tx + tw - bw - 10, y, L"Copy", Look::Main, [this] { copy(overlay_->secret, L"Copied"); }, true);
}

void CrewView::show_secret(const std::wstring& t, const std::wstring& text, const std::wstring& secret) {
  overlay_ = std::make_unique<Secret>(Secret{t, text, secret});
  redraw();
}

void CrewView::toast(const std::wstring& t) {
  toast_ = t;
  SetTimer(hwnd_, TIMER_TOAST, 4000, nullptr);
  redraw();
}

void CrewView::copy(const std::wstring& t, const std::wstring& said) {
  if (!OpenClipboard(hwnd_)) return toast(L"Another app is using the clipboard. Try again.");
  EmptyClipboard();
  const size_t n = (t.size() + 1) * sizeof(wchar_t);
  if (HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, n)) {
    if (void* p = GlobalLock(m)) {
      memcpy(p, t.c_str(), n);
      GlobalUnlock(m);
      if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
    } else GlobalFree(m);
  }
  CloseClipboard();
  toast(said);
}

bool CrewView::sure(const std::wstring& q, bool danger) {
  return MessageBoxW(hwnd_, q.c_str(), L"Lobby Tapes", MB_YESNO | (danger ? MB_ICONWARNING : MB_ICONQUESTION) | MB_DEFBUTTON2) == IDYES;
}

// ---------------------------------------------------------------- pieces

void CrewView::act(D2D1_RECT_F r, Click f) {
  if (overlay_now_) return;
  cv_.hit(r, 1, (int)clicks_.size());
  clicks_.push_back(std::move(f));
}

float CrewView::button_width(const std::wstring& t) { return cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 28; }

float CrewView::button(float x, float y, const std::wstring& t, Look look, Click f, bool from_right) {
  const float bw = button_width(t);
  if (from_right) x -= bw;
  D2D1_RECT_F b{x, y, x + bw, y + 30};
  const bool can = f != nullptr, hov = can && hover(b);
  if (look == Look::Main) cv_.hgrad(b, kCyan, kViolet, !can ? 0.35f : hov ? 1.f : 0.85f, 15);
  else cv_.fill(b, look == Look::Quiet ? kPanel : hov ? kPanel2 : kNight, 1, 15);
  const bool red = look == Look::Danger && hov;
  cv_.stroke(b, red ? kRed : 0xFFFFFF, red ? 0.6f : hov ? 0.22f : 0.1f, 15);
  cv_.text(t, b, 13, look == Look::Main ? kNight : red ? kRed : kText, can ? 1.f : 0.6f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  if (can) act(b, std::move(f));
  return bw;
}

float CrewView::link(float x, float y, const std::wstring& t, Click f, float size) {
  const float tw = cv_.text_width(t, size) + 2;
  D2D1_RECT_F r{x, y, x + tw, y + 24};
  cv_.text(t, r, size, hover(r) ? kText : kCyan);
  act(r, std::move(f));
  return tw;
}

D2D1_RECT_F CrewView::card(float x, float y, float w, float h, UINT32 edge) {
  D2D1_RECT_F r{x, y, x + w, y + h};
  cv_.fill(r, kPanel, 1, 14);
  if (edge) cv_.fill({r.left, r.top + 12, r.left + 3, r.bottom - 12}, edge, 1, 1.5f);
  return r;
}

float CrewView::title(const std::wstring& t, const std::wstring& sub) {
  cv_.text(t, {x_, y_, x_ + w_, y_ + 38}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  y_ += 38;
  if (!sub.empty()) {
    cv_.text(sub, {x_, y_, x_ + w_, y_ + 22}, 14, kMuted);
    y_ += 22;
  }
  return y_ += 18;
}

void CrewView::section(const std::wstring& t, float gap) {
  y_ += gap;
  cv_.text(t, {x_, y_, x_ + w_, y_ + 26}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y_ += 34;
}

void CrewView::meter(D2D1_RECT_F r, double frac, bool warn) {
  const float rad = (r.bottom - r.top) / 2, f = (float)std::clamp(frac, 0.0, 1.0);
  cv_.fill(r, 0xFFFFFF, 0.08f, rad);
  if (f > 0) cv_.hgrad({r.left, r.top, std::max(r.left + 2 * rad, r.left + (r.right - r.left) * f), r.bottom}, kCyan, warn ? kGold : kViolet, 1, rad);
}

void CrewView::avatar(float cx, float cy, float rad, const std::wstring& name, const std::string& state) {
  // The same person always gets the same colours.
  static const UINT32 pairs[][2] = {{kCyan, kViolet}, {kPink, kGold}, {kViolet, kPink}, {kGreen, kCyan}, {kGold, kRed}, {kBlue, kCyan}};
  unsigned sum = 0;
  for (wchar_t c : name) sum = sum * 31 + c;
  cv_.hgrad({cx - rad, cy - rad, cx + rad, cy + rad}, pairs[sum % 6][0], pairs[sum % 6][1], state == "offline" ? 0.4f : 0.95f, rad);
  // The first letter, which may be two units long (an emoji).
  std::wstring first = name.substr(0, !name.empty() && IS_HIGH_SURROGATE(name[0]) ? 2 : 1);
  if (first.size() == 1) CharUpperW(first.data());
  cv_.text(first, {cx - rad, cy - rad - 1, cx + rad, cy + rad}, rad * 0.95f, kNight, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  if (state.empty()) return;
  const UINT32 dot = state == "in_game" ? kGreen : state == "queue" ? kGold : state == "idle" ? kCyan : kMuted;
  const float o = rad * 0.72f;
  cv_.circle({cx + o, cy + o}, 7, kPanel);
  cv_.circle({cx + o, cy + o}, 4.8f, dot);
}

float CrewView::note(const std::wstring& t, UINT32 color, float size) {
  const float h = cv_.para_height(t, w_, size);
  cv_.para(t, {x_, y_, x_ + w_, y_ + h + 4}, size, color);
  y_ += h + 8;
  return h;
}

void CrewView::empty_note(const std::wstring& t) {
  const float h = cv_.para_height(t, w_ - 40, 13.5f);
  D2D1_RECT_F r = card(x_, y_, w_, h + 36);
  cv_.para(t, {r.left + 20, r.top + 18, r.right - 20, r.bottom}, 13.5f, kMuted);
  y_ += h + 36;
}

void CrewView::row_label(const std::wstring& l, const std::wstring& hint, float h, float control_w) {
  const float right = x_ + w_ - control_w - 24;
  cv_.text(l, {x_, y_ + (hint.empty() ? 0 : 6), right, y_ + (hint.empty() ? h : 28)}, 15, kText);
  if (!hint.empty()) cv_.para(hint, {x_, y_ + 29, right, y_ + h}, 12.5f, kMuted);
}
void CrewView::row_end(float h) {
  y_ += h;
  cv_.line({x_, y_ - 0.5f}, {x_ + w_, y_ - 0.5f}, 0xFFFFFF, 0.06f);
}

namespace {
constexpr float kRow = 70, kRowPlain = 54;
}

void CrewView::row_toggle(const std::wstring& l, const std::wstring& hint, bool on, std::function<void(bool)> f) {
  const float h = hint.empty() ? kRowPlain : kRow;
  row_label(l, hint, h, 50);
  D2D1_RECT_F r{x_ + w_ - 50, y_ + h / 2 - 13, x_ + w_, y_ + h / 2 + 13};
  if (on) cv_.hgrad(r, kCyan, kViolet, 1, 13);
  else cv_.fill(r, 0xFFFFFF, 0.14f, 13);
  cv_.circle({on ? r.right - 13 : r.left + 13, (r.top + r.bottom) / 2}, 10, kText);
  act({x_, y_, x_ + w_, y_ + h}, [f = std::move(f), on] { f(!on); });
  row_end(h);
}

void CrewView::choice_box(D2D1_RECT_F r, const std::vector<Opt>& opts, const json& now, std::function<void(const json&)> f, const std::wstring& none) {
  std::wstring shown = none;
  for (auto& o : opts) if (o.value == now) shown = o.label;
  const bool hov = hover(r);
  cv_.fill(r, hov ? kPanel2 : kPanel, 1, 8);
  cv_.stroke(r, 0xFFFFFF, hov ? 0.2f : 0.09f, 8);
  cv_.text(shown, {r.left + 14, r.top, r.right - 30, r.bottom}, 13.5f, kText);
  cv_.text(L"\u25be", {r.right - 26, r.top, r.right - 10, r.bottom}, 13, kMuted);
  act(r, [this, r, opts, now, f = std::move(f)] {
    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < opts.size(); ++i) AppendMenuW(menu, MF_STRING | (opts[i].value == now ? MF_CHECKED : 0), i + 1, opts[i].label.c_str());
    const float s = GetDpiForWindow(hwnd_) / 96.f;
    POINT p{(LONG)(r.left * s), (LONG)(r.bottom * s)};
    ClientToScreen(hwnd_, &p);
    const int got = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (got > 0 && got <= (int)opts.size()) f(opts[(size_t)got - 1].value);
  });
}

void CrewView::row_choice(const std::wstring& l, const std::wstring& hint, const std::vector<Opt>& opts, const json& now, std::function<void(const json&)> f, float w) {
  const float h = hint.empty() ? kRowPlain : kRow;
  row_label(l, hint, h, w);
  std::wstring other;
  if (now.is_number()) other = std::format(L"{:g}", now.get<double>());
  else if (now.is_string()) other = widen(now.get<std::string>());
  choice_box({x_ + w_ - w, y_ + (h - 34) / 2, x_ + w_, y_ + (h + 34) / 2}, opts, now, std::move(f), other);
  row_end(h);
}

void CrewView::row_stepper(const std::wstring& l, const std::wstring& hint, const std::wstring& shown, std::function<void(int)> f) {
  const float h = hint.empty() ? kRowPlain : kRow, w = 190;
  row_label(l, hint, h, w);
  D2D1_RECT_F r{x_ + w_ - w, y_ + (h - 34) / 2, x_ + w_, y_ + (h + 34) / 2};
  auto part = [&](D2D1_RECT_F b, const wchar_t* t, int d) {
    const bool hov = hover(b);
    cv_.fill(b, hov ? kPanel2 : kPanel, 1, 8);
    cv_.stroke(b, 0xFFFFFF, hov ? 0.2f : 0.09f, 8);
    cv_.text(t, b, 15, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    act(b, [f, d] { f(d); });
  };
  part({r.left, r.top, r.left + 38, r.bottom}, L"\u2212", -1);
  part({r.right - 38, r.top, r.right, r.bottom}, L"+", 1);
  cv_.text(shown, {r.left + 40, r.top, r.right - 40, r.bottom}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  row_end(h);
}

// ---------------------------------------------------------------- text boxes

void CrewView::box(const std::string& id, D2D1_RECT_F r, const std::wstring& hint, bool password, const std::wstring& initial, int limit) {
  Box& b = boxes_[id];
  if (b.h && b.hint != hint) {  // another form with a box of the same name: nothing typed there belongs here
    const HWND old = std::exchange(b.h, nullptr);
    DestroyWindow(old);
  }
  if (!b.h) {
    b.hint = hint;
    b.h = CreateWindowExW(0, L"EDIT", initial.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | (password ? ES_PASSWORD : 0), 0, 0, 10, 10, hwnd_, nullptr, inst_, nullptr);
    SendMessageW(b.h, EM_SETLIMITTEXT, (WPARAM)limit, 0);
    SendMessageW(b.h, EM_SETCUEBANNER, TRUE, (LPARAM)hint.c_str());
    SetWindowSubclass(b.h, box_proc, 1, reinterpret_cast<DWORD_PTR>(this));
    b.at = {};
  }
  b.seen = !overlay_now_;
  const bool bad = form_bad_ == id, on = GetFocus() == b.h;
  cv_.fill(r, kPanel2, 1, 9);
  cv_.stroke(r, bad ? kRed : on ? kCyan : 0xFFFFFF, bad ? 0.9f : on ? 0.6f : 0.12f, 9);
  const float th = 21, mid = (r.top + r.bottom) / 2;
  const D2D1_RECT_F at{r.left + 13, mid - th / 2, r.right - 13, mid + th / 2};
  b.at = at;
}

float CrewView::labelled_box(const std::string& id, float x, float y, float w, const std::wstring& label, const std::wstring& hint, bool password,
                             const std::wstring& initial, int limit) {
  cv_.text(label, {x, y, x + w, y + 22}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  box(id, {x, y + 26, x + w, y + 64}, hint, password, initial, limit);
  return 64;
}

std::wstring CrewView::typed(const std::string& id) const {
  auto it = boxes_.find(id);
  if (it == boxes_.end() || !it->second.h) return {};
  std::wstring v((size_t)GetWindowTextLengthW(it->second.h) + 1, L'\0');
  v.resize((size_t)GetWindowTextW(it->second.h, v.data(), (int)v.size()));
  return v;
}

void CrewView::focus(const std::string& id) {
  auto it = boxes_.find(id);
  if (it == boxes_.end() || !it->second.h) return;
  SetFocus(it->second.h);
  SendMessageW(it->second.h, EM_SETSEL, 0, -1);
}

// After drawing: put each box where its frame was drawn, and let go of the ones that weren't.
void CrewView::place_boxes() {
  const UINT dpi = GetDpiForWindow(hwnd_);
  if (!font_ || font_dpi_ != dpi) {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-MulDiv(15, (int)dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    font_dpi_ = dpi;
  }
  const float s = (float)dpi / 96.f;
  for (auto it = boxes_.begin(); it != boxes_.end();) {
    Box& b = it->second;
    if (!b.seen && !overlay_) {
      const HWND h = b.h;
      it = boxes_.erase(it);
      DestroyWindow(h);
      continue;
    }
    if (!b.seen) { ShowWindow(b.h, SW_HIDE); ++it; continue; }
    if ((HFONT)SendMessageW(b.h, WM_GETFONT, 0, 0) != font_) SendMessageW(b.h, WM_SETFONT, (WPARAM)font_, TRUE);
    const RECT want{(LONG)std::lround(b.at.left * s), (LONG)std::lround(b.at.top * s), (LONG)std::lround(b.at.right * s), (LONG)std::lround(b.at.bottom * s)};
    RECT now;
    GetWindowRect(b.h, &now);
    MapWindowPoints(nullptr, hwnd_, reinterpret_cast<POINT*>(&now), 2);
    if (!EqualRect(&want, &now) || !IsWindowVisible(b.h))
      SetWindowPos(b.h, nullptr, want.left, want.top, want.right - want.left, want.bottom - want.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ++it;
  }
}

void CrewView::drop_boxes() {
  auto gone = std::move(boxes_);
  boxes_.clear();
  for (auto& [id, b] : gone) if (b.h) DestroyWindow(b.h);
}

// Tab goes through the boxes from top to bottom.
void CrewView::next_box(HWND from, bool back) {
  std::vector<const Box*> list;
  for (auto& [id, b] : boxes_) if (b.seen) list.push_back(&b);
  std::sort(list.begin(), list.end(), [](auto* a, auto* b) { return a->at.top != b->at.top ? a->at.top < b->at.top : a->at.left < b->at.left; });
  for (size_t i = 0; i < list.size(); ++i) {
    if (list[i]->h != from) continue;
    const Box* to = list[(i + (back ? list.size() - 1 : 1)) % list.size()];
    SetFocus(to->h);
    SendMessageW(to->h, EM_SETSEL, 0, -1);
    // Keep it in sight.
    const float H = cv_.height();
    if (to->at.top < 40) scroll_ = std::max(0.f, scroll_ + to->at.top - 60);
    if (to->at.bottom > H - 40) scroll_ += to->at.bottom - H + 60;
    redraw();
    return;
  }
}

LRESULT CALLBACK CrewView::box_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
  auto* self = reinterpret_cast<CrewView*>(ref);
  switch (m) {
    case WM_KEYDOWN:
      if (wp == VK_TAB) { self->next_box(h, GetKeyState(VK_SHIFT) & 0x8000); return 0; }
      if (wp == VK_RETURN || wp == VK_ESCAPE) { SendMessageW(self->hwnd_, m, wp, lp); return 0; }
      if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
      break;
    case WM_CHAR:  // these would only beep
      if (wp == L'\t' || wp == L'\r' || wp == 27 || wp == 1) return 0;
      break;
    case WM_MOUSEWHEEL: return SendMessageW(self->hwnd_, m, wp, lp);
    case WM_NCDESTROY: RemoveWindowSubclass(h, box_proc, id); break;
  }
  return DefSubclassProc(h, m, wp, lp);
}

// ---------------------------------------------------------------- settings on their way to the server

void CrewView::set(const std::string& key, json value) {
  admin_["/admin/settings"][key] = value;
  unsent_[key] = std::move(value);
  SetTimer(hwnd_, TIMER_SEND, 600, nullptr);  // a few quick clicks on + are one change
  redraw();
}

void CrewView::send_settings() {
  KillTimer(hwnd_, TIMER_SEND);
  if (unsent_.empty()) return;
  json body = std::exchange(unsent_, json::object());
  hub_->call("POST", "/admin/settings", std::move(body), [this](const CrewHub::Answer& a) {
    if (a.ok) {
      if (unsent_.empty()) admin_["/admin/settings"] = a.body;
      toast(L"Saved");
    } else {
      toast(L"Not saved: " + widen(a.error));
      load("/admin/settings");  // show what it really is
    }
    if (page_ == Page::Storage || page_ == Page::Encoding || page_ == Page::Overview) load_page();
  });
}

}  // namespace gl::ui
