// Picking a theme: full window, the theme itself behind it. Comes up after the first setup, and from Settings › Look.
#include <algorithm>
#include <dwmapi.h>
#include <cmath>
#include <format>
#include "gl/themes.h"
#include "ui/backdrop.h"
#include "ui/library.h"
#include "ui/library_parts.h"

namespace gl::ui {

void LibraryWindow::pick_look(bool first, bool slow, const std::string& now) {
  look_ = {first, slow, now, first || page_ == Page::Look ? Page::Home : page_};
  if (page_ != Page::Look) go(Page::Look);
  picking_look(true);
  if (first) {
    backdrop().begin_bright();  // the setup ends in the light, and the first look comes out of it
    look_.id.clear();
    try_look(slow ? "low" : !now.empty() ? now : themes_.front().id);  // forest is the first in the list
  }
  SetFocus(hwnd_);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::try_look(const std::string& id) {
  if (id == look_.id) return;
  const auto it = std::find_if(themes_.begin(), themes_.end(), [&](auto& t) { return t.id == id; });
  if (it == themes_.end() || it->needs_app) return;
  look_.id = id;
  if (on_try_theme) on_try_theme(id);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::take_look() {
  const std::string id = look_.id;
  picking_look(false);
  go(look_.back);
  if (on_take_theme) on_take_theme(id);
}

bool LibraryWindow::look_click(int id, int arg) {
  if (page_ != Page::Look) return false;
  if (id == H_THEME && arg >= 0 && arg < (int)themes_.size()) try_look(std::string(themes_[(size_t)arg].id));
  else if (id == H_THEME_TAKE) take_look();
  else return false;
  return true;
}

bool LibraryWindow::look_key(WPARAM key) {
  if (page_ != Page::Look) return false;
  int at = 0, n = (int)themes_.size();
  for (int i = 0; i < n; ++i) if (themes_[(size_t)i].id == look_.id) at = i;
  if (key == VK_LEFT || key == VK_RIGHT) {
    for (int i = 1; i <= n; ++i) {
      const auto& t = themes_[(size_t)(((at + (key == VK_RIGHT ? i : -i)) % n + n) % n)];
      if (!t.needs_app) { try_look(std::string(t.id)); break; }
    }
  } else if (key == VK_RETURN || key == VK_SPACE || key == VK_ESCAPE) take_look();
  return true;  // nothing else means anything here
}

void LibraryWindow::paint_look() {
  const float W = cv_.width(), H = cv_.height(), pad = std::clamp(W * 0.03f, 24.f, 60.f);
  const int n = (int)themes_.size();
  const float gap = 14, cw = std::min(470.f, (W - 2 * pad - gap * (n - 1)) / std::max(1, n)), ph = std::clamp(H * 0.15f, 80.f, 150.f), ch = ph + 74;
  const float end = H - 28, cards = end - 52 - 20 - ch;
  float y = cards - 100;
  cv_.text(look_.first ? L"Pick your look" : L"Themes", {pad, y, W - pad, y + 54}, 42, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  cv_.text(look_.first ? L"You can change it any time in Settings." : L"Click one to see it right away.", {pad + 2, y + 56, W - pad, y + 82}, 17, 0xFFFFFF, 0.82f);
  float x = pad;
  std::wstring name = L"Low performance", note;
  for (int i = 0; i < n; ++i, x += cw + gap) {
    const auto& t = themes_[(size_t)i];
    const bool on = t.id == look_.id, hov = hover_id_ == H_THEME && hover_arg_ == i && !t.needs_app;
    const D2D1_RECT_F r{x, cards - (hov ? 3 : 0), x + cw, cards + ch - (hov ? 3 : 0)};
    if (on) name = t.name;
    cv_.fill(r, kPanel, 1, 13);
    cv_.push_clip({r.left, r.top, r.right, r.top + ph});
    const D2D1_RECT_F pic{r.left, r.top, r.right, r.top + ph + 13};
    if (t.picture.empty() || !cv_.picture(t.picture, pic, 13, t.needs_app ? 0.4f : 1.f)) {  // the app as it is, small
      cv_.fill(pic, 0x0D0B1D, 1, 13);
      const float s = std::min(cw / 300, ph / 100), bx = r.left + (cw - 260 * s) / 2, by = r.top + (ph - 66 * s) / 2;
      for (int k = 0; k < 3; ++k) {
        const D2D1_RECT_F b{bx + k * 90 * s, by, bx + (k * 90 + 80) * s, by + 66 * s};
        cv_.fill(b, 0x1C1837, 1, 6 * s);
        cv_.fill({b.left + 8 * s, b.bottom - 22 * s, b.left + 52 * s, b.bottom - 17 * s}, 0x4A4373, 1, 2);
        cv_.fill({b.left + 8 * s, b.bottom - 12 * s, b.left + 34 * s, b.bottom - 8 * s}, 0x22D3EF, 0.8f, 2);
      }
    }
    cv_.pop_clip();
    cv_.stroke(r, on ? kCyan : 0xFFFFFF, on ? 1.f : hov ? 0.3f : 0.14f, 13, on ? 2.5f : 1.f);
    cv_.text(t.name, {r.left + 16, r.top + ph + 9, r.right - 16, r.top + ph + 34}, 17, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const std::wstring under = t.needs_app ? L"Update Lobby Tapes for this one" : !t.trouble.empty() ? t.trouble
                               : t.busy    ? std::format(L"Getting it: {}%", t.percent) : t.line;
    cv_.text(under, {r.left + 16, r.top + ph + 34, r.right - 16, r.top + ph + 58}, 14, !t.trouble.empty() ? kGold : 0xFFFFFF, !t.trouble.empty() ? 1.f : 0.72f);
    if (t.busy) {
      cv_.fill({r.left + 16, r.bottom - 11, r.right - 16, r.bottom - 8}, 0xFFFFFF, 0.14f, 1.5f);
      cv_.fill({r.left + 16, r.bottom - 11, r.left + 16 + (cw - 32) * std::max(2, t.percent) / 100, r.bottom - 8}, kCyan, 1, 1.5f);
    }
    if (look_.first && t.id == (look_.slow ? std::string("low") : themes_.front().id)) {
      const std::wstring s = look_.slow ? L"Best for this PC" : L"Recommended";
      const float tw = cv_.text_width(s, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 22;
      const D2D1_RECT_F b{r.right - 10 - tw, r.top + 10, r.right - 10, r.top + 34};
      cv_.fill(b, kCyan, 1, 12);
      cv_.text(s, b, 13, kNight, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (!t.needs_app) cv_.hit(r, H_THEME, i);
  }
  if (look_.slow) note = look_.id == "low" ? L"In the test your PC needed its power for recording, so we picked the lighter look. You can take another one if you like."
                                           : L"This one moves, so it asks a bit more of your PC. If a game ever feels slower, change it in Settings.";
  const std::wstring go_on = look_.first ? L"Start with " + name : L"Done";
  const float bw = cv_.text_width(go_on, 17, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 56;
  const D2D1_RECT_F b{W - pad - bw, end - 52, W - pad, end};
  cv_.hgrad(b, kCyan, kViolet, hover_id_ == H_THEME_TAKE ? 1.f : 0.92f, 13);
  cv_.text(go_on, b, 17, kNight, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  cv_.hit(b, H_THEME_TAKE);
  if (!note.empty()) cv_.para(note, {pad, end - 46, b.left - 24, end + 8}, 14.5f, 0xFFFFFF, 0.8f);
}

// Which place the picture shows, and whether it moves: only while you're using this window, never during a game.
void LibraryWindow::picture_rest() {
  const int place = page_ == Page::Game ? 1 : page_ == Page::Match ? 2 : page_ == Page::Crew ? 3 : page_ == Page::Settings ? 4 : 0;
  backdrop().go(place);
  backdrop().move(active_ && !in_game_ && IsWindowVisible(hwnd_));
}

void LibraryWindow::wear_caption() {
  const UINT32 c = themed(kNight);
  const COLORREF cap = RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
  DwmSetWindowAttribute(hwnd_, 35 /*DWMWA_CAPTION_COLOR*/, &cap, sizeof cap);
}

void LibraryWindow::picture_moved() {
  const bool all = look_moves();
  if (all && hwnd_) wear_caption();
  if (!hwnd_ || !IsWindowVisible(hwnd_) || IsIconic(hwnd_)) return;
  if (all) {
    RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);  // the pages in it and their text boxes too
    return;
  }
  cv_.picture_soon();
  if (page_ == Page::Crew && crew_view_) crew_view_->picture_moved();
  if (page_ == Page::Packs && packs_view_) packs_view_->picture_moved();
  if (page_ == Page::Settings && on_settings_picture) on_settings_picture();
}

}  // namespace gl::ui
