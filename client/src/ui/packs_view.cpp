#include "ui/packs_view.h"
#include "ui/ambience.h"
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "../guard.h"
#include "gl/util.h"

namespace gl::ui {
using nlohmann::json;

namespace {
constexpr float kPad = 32, kGap = 16, kCard = 104;
constexpr UINT_PTR TIMER_TOAST = 1, TIMER_TICK = 2;
COLORREF cr(UINT32 c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

std::wstring how_it_works(const PackStore::Item& p) {
  if (p.built_in) return L"Comes with the app";
  if (p.needs == packs::StorePack::Steps) return L"One setting in the game, with a guide";
  return p.needs == packs::StorePack::Switch ? L"The app switches it on for you" : L"Works by itself";
}
}  // namespace

void PacksView::create(HINSTANCE inst, HWND parent, PackStore* store) {
  inst_ = inst;
  store_ = store;
  box_brush_ = CreateSolidBrush(cr(kPanel2));
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesPacks";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  RegisterClassExW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, L"LobbyTapesPacks", L"Game packs", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 100, 100, parent, nullptr, inst, this);
}

void PacksView::visible(bool on) {
  if (on == visible_) return;
  visible_ = on;
  if (on) {
    store_->look(true);
    SetTimer(hwnd_, TIMER_TICK, 1000, nullptr);
  } else {
    KillTimer(hwnd_, TIMER_TICK);
    keep_answers();
    wants_.clear();
  }
}

void PacksView::open(const std::string& id) {
  keep_answers();
  open_ = id;
  wants_.clear();
  scroll_ = 0;
  drop_boxes();
  redraw();
}

void PacksView::changed() {
  if (!wants_.empty()) {
    const auto i = store_->item(wants_);
    if (i && i->here && !i->busy) {
      const auto p = store_->pack(wants_);
      const std::string id = std::exchange(wants_, {});
      // Straight on to the guide, while they still want it.
      if (visible_ && p && (!p->guide.empty() || !p->ask.empty() || !p->setup.empty())) open(id);
      else {
        toast_ = widen(i->name) + L" is ready. Your next recording gets its moments by itself.";
        SetTimer(hwnd_, TIMER_TOAST, 5000, nullptr);
      }
    } else if (i && !i->busy) wants_.clear();
  }
  redraw();
}

void PacksView::demo_search(const std::wstring& t) {
  search_ = t;
  if (auto b = boxes_.find("search"); b != boxes_.end() && b->second.h) SetWindowTextW(b->second.h, t.c_str());
  redraw();
}

float PacksView::dip(int px) const { return px * 96.f / (float)GetDpiForWindow(hwnd_); }

LRESULT CALLBACK PacksView::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<PacksView*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<PacksView*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("game packs page", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT PacksView::handle(UINT m, WPARAM wp, LPARAM lp) {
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
      if (HIWORD(wp) == EN_CHANGE && open_.empty()) {
        search_ = typed("search");
        scroll_ = 0;
      }
      if (HIWORD(wp) == EN_CHANGE || HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS) redraw();
      if (HIWORD(wp) == EN_KILLFOCUS) keep_answers();
      return 0;
    case WM_TIMER:
      if (wp == TIMER_TOAST) { KillTimer(hwnd_, TIMER_TOAST); toast_.clear(); }
      redraw();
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
        const Click f = clicks_[(size_t)h->arg];  // a copy: the click may redraw the page, and the list with it
        if (f) f();
        redraw();
      }
      return 0;
    }
    case WM_MOUSEWHEEL:
      scroll_ = std::clamp(scroll_ - GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 90.f, 0.f, std::max(0.f, content_h_ - cv_.height()));
      redraw();
      return 0;
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE && !open_.empty()) { open(""); return 0; }
      if (wp == VK_ESCAPE && !search_.empty()) { demo_search(L""); return 0; }
      return SendMessageW(GetParent(hwnd_), m, wp, lp);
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

void PacksView::paint() {
  if (!cv_.begin(hwnd_)) return;
  cv_.clear(kNight);
  clicks_.clear();
  for (auto& [id, b] : boxes_) b.seen = false;
  const float W = cv_.width();
  y_ = 26 - scroll_;
  const auto item = open_.empty() ? std::nullopt : store_->item(open_);
  if (item) {
    w_ = std::min(W - 2 * kPad, 760.f);
    x_ = (W - w_) / 2;
    paint_pack(*item);
  } else {
    open_.clear();
    w_ = std::min(W - 2 * kPad, 1120.f);
    x_ = (W - w_) / 2;
    paint_list(store_->list());
  }
  content_h_ = y_ + scroll_ + 34;
  if (const float most = std::max(0.f, content_h_ - cv_.height()); scroll_ > most) {
    scroll_ = most;
    redraw();
  }
  if (!toast_.empty()) {
    const float tw = std::min(cv_.text_width(toast_, 14) + 40, W - 40), H = cv_.height();
    D2D1_RECT_F r{(W - tw) / 2, H - 64, (W + tw) / 2, H - 24};
    cv_.fill(r, kPanel2, 0.98f, 20);
    cv_.stroke(r, kCyan, 0.5f, 20);
    cv_.text(toast_, {r.left + 14, r.top, r.right - 14, r.bottom}, 14, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  cv_.end();
}

// Its first letter on two colours: the same game always gets the same ones.
void PacksView::tile(const PackStore::Item& p, D2D1_RECT_F r) {
  static const UINT32 pairs[][2] = {{kCyan, kViolet}, {kPink, kGold}, {kViolet, kPink}, {kGreen, kCyan}, {kGold, kRed}, {kBlue, kCyan}};
  unsigned sum = 0;
  for (char c : p.id) sum = sum * 31 + (unsigned char)c;
  cv_.hgrad(r, pairs[sum % 6][0], pairs[sum % 6][1], 0.92f, 12);
  std::wstring first = widen(p.name).substr(0, 1);
  CharUpperW(first.data());
  cv_.text(first, r, (r.bottom - r.top) * 0.46f, kNight, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void PacksView::paint_list(const PackStore::List& l) {
  cv_.text(L"Game packs", {x_, y_, x_ + w_, y_ + 38}, 26, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  y_ += 40;
  const std::wstring about = L"With its pack a game tells the app what happens: kills, goals, best laps. Your recordings get their moments by themselves, and your crew's videos line up better.";
  const float ah = cv_.para_height(about, w_, 14);
  cv_.para(about, {x_, y_, x_ + w_, y_ + ah + 4}, 14, kMuted);
  y_ += ah + 18;

  const float chips = 250;
  box("search", {x_, y_, x_ + w_ - chips, y_ + 40}, L"Search for a game", search_);
  float cx = x_ + w_;
  auto chip = [&](const std::wstring& t, bool on, Click f) {
    const float tw = cv_.text_width(t, 13.5f, on ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL) + 28;
    D2D1_RECT_F r{cx - tw, y_ + 4, cx, y_ + 36};
    cv_.fill(r, on ? kPanel2 : hover(r) ? kPanel2 : kPanel, 1, 16);
    cv_.stroke(r, on ? kCyan : 0xFFFFFF, on ? 0.6f : 0.09f, 16);
    cv_.text(t, r, 13.5f, on ? kText : kMuted, 1, on ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    act(r, std::move(f));
    cx -= tw + 8;
  };
  const auto here = std::count_if(l.packs.begin(), l.packs.end(), [](auto& p) { return p.here; });
  chip(std::format(L"On this PC \u00b7 {}", here), mine_, [this] { mine_ = true; scroll_ = 0; });
  chip(L"All", !mine_, [this] { mine_ = false; scroll_ = 0; });
  y_ += 58;

  // Search knows short names too (csgo, poe2).
  std::vector<packs::StorePack> plain(l.packs.begin(), l.packs.end());
  std::vector<const PackStore::Item*> show;
  for (auto* p : packs::search(plain, narrow(search_))) {
    const auto& i = l.packs[(size_t)(p - plain.data())];
    if (!mine_ || i.here) show.push_back(&i);
  }

  if (l.packs.size() <= 2 && !mine_) {  // only the built-in ones: no list from GitHub yet
    const std::wstring t = !l.error.empty() ? L"The list of packs can't be loaded right now. " + widen(l.error) : std::wstring(L"Getting the list\u2026");
    D2D1_RECT_F r{x_, y_, x_ + w_, y_ + 56};
    cv_.fill(r, kPanel, 1, 14);
    cv_.text(t, {r.left + 20, r.top, r.right - 130, r.bottom}, 14, kText);
    if (!l.error.empty() && !l.looking) button(r.right - 14, r.top + 13, L"Try again", false, [this] { store_->look(true); }, true);
    y_ += 74;
  }
  if (show.empty()) {
    D2D1_RECT_F r{x_, y_, x_ + w_, y_ + 88};
    cv_.fill(r, kPanel, 1, 14);
    cv_.para(L"There's no pack for that game yet. It's still recorded, and you mark moments yourself with Ctrl+Alt+M.", {r.left + 20, r.top + 24, r.right - 20, r.bottom}, 14, kMuted);
    y_ += 100;
    return;
  }

  const int cols = w_ >= 780 ? 2 : 1;
  const float cw = (w_ - (cols - 1) * kGap) / cols;
  for (size_t i = 0; i < show.size(); ++i) {
    const auto& p = *show[i];
    const float cx0 = x_ + (float)(i % (size_t)cols) * (cw + kGap), cy = y_ + (float)(i / (size_t)cols) * (kCard + kGap);
    D2D1_RECT_F r{cx0, cy, cx0 + cw, cy + kCard};
    if (r.bottom < -20 || r.top > cv_.height() + 20) continue;
    const bool hov = hover(r);
    cv_.fill(r, hov ? kPanel2 : kPanel, 1, 14);
    cv_.stroke(r, 0xFFFFFF, hov ? 0.16f : 0.06f, 14);
    if (!p.built_in) act(r, [this, id = p.id] { open(id); });
    tile(p, {r.left + 16, r.top + 16, r.left + 64, r.top + 64});
    const float tx = r.left + 80;
    float right = r.right - 16;
    // What a click does, at the right.
    if (p.built_in) right -= cv_.tag(right - cv_.text_width(L"BUILT IN", 11, DWRITE_FONT_WEIGHT_SEMI_BOLD) - 14, r.top + 31, L"BUILT IN", kMuted) + 10;
    else if (p.busy) {
      const std::wstring t = L"Getting it\u2026";
      cv_.text(t, {right - 90, r.top + 16, right, r.top + 46}, 13, kCyan, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
      right -= 100;
    } else if (p.here) {
      cv_.text(L"\u2713 On this PC", {right - 100, r.top + 16, right, r.top + 46}, 13, kGreen, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
      right -= 110;
    } else if (p.needs_app) {
      cv_.text(L"Update the app first", {right - 140, r.top + 16, right, r.top + 46}, 13, kGold, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
      right -= 150;
    } else right -= button(right, r.top + 16, L"Get", true, [this, id = p.id] { wants_ = id; store_->get(id); }, true) + 10;
    cv_.text(widen(p.name), {tx, r.top + 15, right, r.top + 41}, 16.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    cv_.text(p.error.empty() ? how_it_works(p) : widen(p.error), {tx, r.top + 41, right, r.top + 61}, 12.5f, p.error.empty() ? kCyan : kRed, 0.9f);
    cv_.para(widen(p.tells), {tx, r.top + 68, r.right - 16, r.bottom - 8}, 13, kMuted);
  }
  y_ += (float)((show.size() + (size_t)cols - 1) / (size_t)cols) * (kCard + kGap);
}

void PacksView::paint_pack(const PackStore::Item& p) {
  {
    const std::wstring t = L"\u2039  All game packs";
    D2D1_RECT_F r{x_, y_, x_ + cv_.text_width(t, 14) + 4, y_ + 26};
    cv_.text(t, r, 14, hover(r) ? kText : kCyan);
    act(r, [this] { open(""); });
    y_ += 44;
  }
  tile(p, {x_, y_, x_ + 64, y_ + 64});
  float right = x_ + w_;
  if (p.busy) cv_.text(L"Getting it\u2026", {right - 120, y_ + 4, right, y_ + 34}, 14, kCyan, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
  else if (p.here) {
    button(right, y_ + 4, L"Remove", false, [this, id = p.id, name = widen(p.name)] {
      if (MessageBoxW(hwnd_, (L"Remove the game pack for " + name + L"?\n\nThe game is still recorded, only without its own moments. Your recordings stay as they are.").c_str(), L"Lobby Tapes",
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
      drop_boxes();
      store_->remove(id);
    }, true);
    if (p.newer) button(right - 96, y_ + 4, L"Update", true, [this, id = p.id] { store_->get(id); }, true);
  } else if (p.needs_app) cv_.text(L"Update the app first", {right - 160, y_ + 4, right, y_ + 34}, 14, kGold, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  else button(right, y_ + 4, L"Get this pack", true, [this, id = p.id] { store_->get(id); }, true);
  right -= p.here && p.newer ? 190 : 150;
  cv_.text(widen(p.name), {x_ + 82, y_ + 2, right, y_ + 36}, 23, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  cv_.text(p.here ? std::format(L"On this PC \u00b7 version {}", store_->pack(p.id) ? store_->pack(p.id)->version : p.version) : how_it_works(p), {x_ + 82, y_ + 38, right, y_ + 60}, 13.5f, p.here ? kGreen : kCyan);
  y_ += 84;

  auto say = [&](const std::wstring& t, UINT32 c, float size = 14.5f, float gap = 10) {
    const float h = cv_.para_height(t, w_, size);
    cv_.para(t, {x_, y_, x_ + w_, y_ + h + 4}, size, c);
    y_ += h + gap;
  };
  say(L"What it marks: " + widen(p.tells) + L".", kText);
  if (!p.error.empty()) say(widen(p.error), kRed);
  const auto pack = store_->pack(p.id);
  if (!pack) return say(L"Get the pack, and the next recording of this game has its moments. " + std::wstring(p.needs == packs::StorePack::Steps ? L"It needs one setting in the game: you see how right after." : L""), kMuted);
  if (!pack->note.empty()) say(widen(pack->note), kMuted);

  // Is it working?
  if (const int64_t heard = store_->heard(p.id)) {
    const int64_t min = std::max<int64_t>(0, unix_ms() - heard) / 60'000;
    say((pack->after.empty() ? L"\u2713 It works: the game last told us something " : L"\u2713 It works: the last moments came ") + (min < 2 ? std::wstring(L"just now") : min < 60 ? std::format(L"{} minutes ago", min) : min < 48 * 60 ? std::format(L"{} hours ago", min / 60) : std::format(L"{} days ago", min / 1440)) + L".", kGreen);
  } else say(pack->after.empty() ? L"Nothing from the game yet. Play a round and look here again." : L"Nothing yet. Play a match, and its moments come by themselves afterwards. Recordings of the last two weeks get theirs too.", kMuted);
  if (store_->waits_for_game(*pack)) say(L"The app has to see the game once to switch this on. Start the game, let it record, then close it and start it again.", kGold);
  else if (!pack->setup.empty() && !store_->heard(p.id)) say(L"If the game is open right now, close it and start it again once.", kGold);

  if (!pack->ask.empty()) {
    y_ += 12;
    const auto answers = store_->answers(p.id);
    for (auto& a : pack->ask) {
      const std::wstring q = widen(a.text);
      const float h = cv_.para_height(q, w_, 14);
      cv_.para(q, {x_, y_, x_ + w_, y_ + h + 4}, 14, kText);
      y_ += h + 8;
      const auto it = answers.find(a.name);
      box("ask " + a.name, {x_, y_, x_ + std::min(w_, 380.f), y_ + 40}, L"Type it here", it == answers.end() ? L"" : widen(it->second));
      y_ += 54;
    }
  }
  if (!pack->guide.empty()) guide(*pack);
}

void PacksView::guide(const packs::Pack2& p) {
  y_ += 14;
  cv_.text(L"Switch it on in the game", {x_, y_, x_ + w_, y_ + 30}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y_ += 42;
  int n = 0;
  for (auto& s : p.guide) {
    const std::wstring t = widen(s.text);
    const float tx = x_ + 46, tw = w_ - 46 - 20, th = cv_.para_height(t, tw, 14.5f);
    const float mh = s.draw.is_null() ? 0 : menu_height(s.draw) + 14, ch = s.copy.empty() ? 0 : 46;
    D2D1_RECT_F r{x_, y_, x_ + w_, y_ + 18 + std::max(th, 26.f) + mh + ch + 18};
    cv_.fill(r, kPanel, 1, 14);
    cv_.hgrad({x_ + 12, y_ + 16, x_ + 36, y_ + 40}, kCyan, kViolet, 1, 12);
    cv_.text(std::to_wstring(++n), {x_ + 12, y_ + 16, x_ + 36, y_ + 40}, 13, kNight, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.para(t, {tx, y_ + 18, tx + tw, y_ + 22 + th}, 14.5f, kText);
    float at = y_ + 18 + std::max(th, 26.f) + 8;
    if (ch > 0) {
      const std::wstring c = widen(s.copy);
      const float bw = cv_.text_width(L"Copy", 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 28, cw = std::min(cv_.text_width(c, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 28, tw - bw - 10);
      D2D1_RECT_F b{tx, at, tx + cw, at + 34};
      cv_.fill(b, kNight, 1, 8);
      cv_.stroke(b, kCyan, 0.4f, 8);
      cv_.text(c, {b.left + 14, b.top, b.right - 10, b.bottom}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      button(b.right + 10, at + 2, L"Copy", false, [this, c] { copy(c); });
      at += ch;
    }
    if (mh > 0) menu(s.draw, {tx, at + 4, tx + std::min(tw, 520.f), at + 4 + mh - 14});
    y_ = r.bottom + 12;
  }
  if (!p.guide_link.empty()) {
    const std::wstring t = L"Open the game's own page about it";
    D2D1_RECT_F r{x_, y_, x_ + cv_.text_width(t, 14) + 4, y_ + 26};
    cv_.text(t, r, 14, hover(r) ? kText : kCyan);
    act(r, [url = widen(p.guide_link)] { ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
    y_ += 34;
  }
}

float PacksView::menu_height(const json& d) const {
  return 34 + (d.contains("tabs") && !d["tabs"].empty() ? 34 : 0) + 34.f * (float)d["rows"].size() + 10;
}

// Our own simple picture of a menu, in the greys every game has, with a ring around what to look for.
void PacksView::menu(const json& d, D2D1_RECT_F r) {
  cv_.fill(r, 0x23262E, 1, 8);
  cv_.stroke(r, 0xFFFFFF, 0.14f, 8);
  cv_.fill({r.left, r.top, r.right, r.top + 34}, 0x2F333D, 1, 8);
  cv_.text(widen(d["title"].get<std::string>()), {r.left + 14, r.top, r.right - 60, r.top + 34}, 13.5f, 0xE8EAF0, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  for (int i = 0; i < 3; ++i) cv_.circle({r.right - 18 - i * 14.f, r.top + 17}, 3.5f, 0x596070);
  float y = r.top + 34;
  if (d.contains("tabs") && !d["tabs"].empty()) {
    float x = r.left + 14;
    int i = 0;
    for (auto& t : d["tabs"]) {
      const std::wstring s = widen(t.get<std::string>());
      const bool on = i++ == d.value("tab", 0);
      const float tw = cv_.text_width(s, 12.5f, on ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
      if (x + tw > r.right - 10) break;
      cv_.text(s, {x, y, x + tw + 4, y + 32}, 12.5f, on ? 0xFFFFFF : 0x9AA1B0, 1, on ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
      if (on) cv_.fill({x, y + 29, x + tw, y + 31}, kCyan);
      x += tw + 22;
    }
    cv_.line({r.left, y + 32.5f}, {r.right, y + 32.5f}, 0xFFFFFF, 0.1f);
    y += 34;
  }
  y += 4;
  for (auto& row : d["rows"]) {
    const bool ring = row.size() > 2 && row[2].is_number() && row[2].get<double>() != 0;
    D2D1_RECT_F b{r.left + 8, y + 2, r.right - 8, y + 32};
    if (ring) {
      cv_.fill(b, kCyan, 0.12f, 7);
      cv_.stroke(b, kCyan, 1, 7, 1.8f);
    }
    const std::wstring name = widen(row[0].get<std::string>()), value = widen(row[1].get<std::string>());
    const float vw = value.empty() ? 0 : std::min(cv_.text_width(value, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 6, (b.right - b.left) * 0.62f);
    cv_.text(name, {b.left + 10, b.top, b.right - vw - 16, b.bottom}, 13, ring ? 0xFFFFFF : 0xB7BDCA);
    cv_.text(value, {b.right - vw - 10, b.top, b.right - 10, b.bottom}, 13, ring ? kCyan : 0x9AA1B0, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    y += 34;
  }
}

// ---------------------------------------------------------------- pieces

void PacksView::act(D2D1_RECT_F r, Click f) {
  cv_.hit(r, 1, (int)clicks_.size());
  clicks_.push_back(std::move(f));
}

float PacksView::button(float x, float y, const std::wstring& t, bool main, Click f, bool from_right) {
  const float bw = cv_.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 28;
  if (from_right) x -= bw;
  D2D1_RECT_F b{x, y, x + bw, y + 30};
  const bool hov = hover(b);
  if (main) cv_.hgrad(b, kCyan, kViolet, hov ? 1.f : 0.85f, 15);
  else cv_.fill(b, hov ? kPanel2 : kNight, 1, 15);
  cv_.stroke(b, 0xFFFFFF, hov ? 0.22f : 0.1f, 15);
  cv_.text(t, b, 13, main ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  act(b, std::move(f));
  return bw;
}

void PacksView::copy(const std::wstring& t) {
  if (OpenClipboard(hwnd_)) {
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
    toast_ = L"Copied. Paste it with Ctrl+V.";
  } else toast_ = L"Another app is using the clipboard. Try again.";
  SetTimer(hwnd_, TIMER_TOAST, 3000, nullptr);
  redraw();
}

void PacksView::box(const std::string& id, D2D1_RECT_F r, const std::wstring& hint, const std::wstring& now) {
  Box& b = boxes_[id];
  if (!b.h) {
    b.h = CreateWindowExW(0, L"EDIT", now.c_str(), WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_, nullptr, inst_, nullptr);
    SendMessageW(b.h, EM_SETLIMITTEXT, 80, 0);
    SendMessageW(b.h, EM_SETCUEBANNER, TRUE, (LPARAM)hint.c_str());
    SetWindowSubclass(b.h, box_proc, 1, reinterpret_cast<DWORD_PTR>(this));
  }
  b.seen = true;
  const bool on = GetFocus() == b.h;
  cv_.fill(r, kPanel2, 1, 10);
  cv_.stroke(r, on ? kCyan : 0xFFFFFF, on ? 0.6f : 0.12f, 10);
  const float mid = (r.top + r.bottom) / 2;
  b.at = {r.left + 14, mid - 10.5f, r.right - 14, mid + 10.5f};
}

std::wstring PacksView::typed(const std::string& id) const {
  const auto it = boxes_.find(id);
  if (it == boxes_.end() || !it->second.h) return {};
  std::wstring v((size_t)GetWindowTextLengthW(it->second.h) + 1, L'\0');
  v.resize((size_t)GetWindowTextW(it->second.h, v.data(), (int)v.size()));
  return v;
}

void PacksView::keep_answers() {
  if (open_.empty()) return;
  const auto now = store_->answers(open_);
  for (auto& [id, b] : boxes_) {
    if (id.rfind("ask ", 0) != 0) continue;
    const std::string name = id.substr(4), text = trim(narrow(typed(id)));
    const auto it = now.find(name);
    if (text != (it == now.end() ? std::string() : it->second)) store_->answer(open_, name, text);
  }
}

void PacksView::place_boxes() {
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
    if (!b.seen) {
      const HWND h = b.h;
      it = boxes_.erase(it);
      DestroyWindow(h);
      continue;
    }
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

void PacksView::drop_boxes() {
  auto gone = std::move(boxes_);
  boxes_.clear();
  for (auto& [id, b] : gone) if (b.h) DestroyWindow(b.h);
}

LRESULT CALLBACK PacksView::box_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
  auto* self = reinterpret_cast<PacksView*>(ref);
  switch (m) {
    case WM_KEYDOWN:
      if (wp == VK_ESCAPE) { SendMessageW(self->hwnd_, m, wp, lp); return 0; }
      if (wp == VK_RETURN) { self->keep_answers(); SetFocus(self->hwnd_); return 0; }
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

}  // namespace gl::ui
