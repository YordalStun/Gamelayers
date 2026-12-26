#include "ui/edit_line.h"
#include <algorithm>
#include <cwctype>

namespace gl::ui {
namespace {

constexpr float kSize = 19, kPad = 18;

bool put_on_clipboard(HWND h, const std::wstring& s) {
  if (!OpenClipboard(h)) return false;
  EmptyClipboard();
  if (HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t))) {
    std::copy(s.c_str(), s.c_str() + s.size() + 1, static_cast<wchar_t*>(GlobalLock(m)));
    GlobalUnlock(m);
    if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
  }
  CloseClipboard();
  return true;
}

std::wstring from_clipboard(HWND h) {
  std::wstring s;
  if (!OpenClipboard(h)) return s;
  if (HANDLE m = GetClipboardData(CF_UNICODETEXT))
    if (auto* p = static_cast<const wchar_t*>(GlobalLock(m))) {
      s.assign(p, std::min<size_t>(wcsnlen(p, GlobalSize(m) / sizeof(wchar_t)), 4000));
      GlobalUnlock(m);
    }
  CloseClipboard();
  for (auto& c : s) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
  const size_t first = s.find_first_not_of(L' ');
  if (first == std::wstring::npos) return {};
  return s.substr(first, s.find_last_not_of(L' ') - first + 1);
}

}  // namespace

std::wstring EditLine::shown() const { return secret ? std::wstring(text.size(), L'\u2022') : text; }

float EditLine::x_of(size_t i) const {
  if (!fmt_ || i == 0) return 0;
  const std::wstring s = shown();
  Microsoft::WRL::ComPtr<IDWriteTextLayout> lay;
  if (FAILED(dwrite()->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt_, 100000, 100, &lay))) return 0;
  if (i >= s.size()) {
    DWRITE_TEXT_METRICS all{};
    lay->GetMetrics(&all);
    return all.widthIncludingTrailingWhitespace;
  }
  FLOAT x = 0, y = 0;
  DWRITE_HIT_TEST_METRICS m{};
  lay->HitTestTextPosition((UINT32)std::min(i, s.size()), FALSE, &x, &y, &m);
  return x;
}

size_t EditLine::at(float x) const {
  const std::wstring s = shown();
  if (!fmt_ || s.empty()) return 0;
  Microsoft::WRL::ComPtr<IDWriteTextLayout> lay;
  if (FAILED(dwrite()->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt_, 100000, 100, &lay))) return 0;
  BOOL tail = FALSE, in = FALSE;
  DWRITE_HIT_TEST_METRICS m{};
  lay->HitTestPoint(x - r_.left - kPad + scroll_, 10, &tail, &in, &m);
  return std::min(s.size(), (size_t)m.textPosition + (tail ? m.length : 0));
}

void EditLine::paint(Canvas& cv, D2D1_RECT_F r, bool focused, bool caret_on, bool mark) {
  r_ = r;
  fmt_ = cv.format(kSize, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_LEADING, false);
  if (focused) cv.stroke({r.left - 4, r.top - 4, r.right + 4, r.bottom + 4}, 0x788CFF, 0.20f, 17, 4);
  cv.fill(r, 0xFFFFFF, focused ? 0.11f : 0.075f, 14);
  cv.stroke(r, focused ? 0x7BA7F7 : 0xFFFFFF, focused ? 1.f : 0.17f, 14, 1.5f);
  const float left = r.left + kPad, right = r.right - kPad - (mark ? 32 : 0), wide = right - left;
  if (text.empty()) {
    cv.text(hint, {left, r.top, right, r.bottom}, kSize, 0x9A97AB);
  } else {
    const float caret = x_of(b_), all = x_of(text.size());
    if (!focused) scroll_ = 0;
    else scroll_ = std::clamp(scroll_, std::max(0.f, caret - wide + 3), caret);
    scroll_ = std::min(scroll_, std::max(0.f, all - wide + 3));
    cv.push_clip({left - 1, r.top, right + 2, r.bottom});
    if (focused && a_ != b_) {
      const float x0 = x_of(std::min(a_, b_)), x1 = x_of(std::max(a_, b_));
      cv.fill({left + x0 - scroll_, r.top + 14, left + x1 - scroll_, r.bottom - 14}, 0x4F7BFF, 0.55f, 3);
    }
    cv.text(shown(), {left - scroll_, r.top, left - scroll_ + all + 40, r.bottom}, kSize, 0xF1EFF8, 1, DWRITE_FONT_WEIGHT_MEDIUM);
    cv.pop_clip();
  }
  if (focused && caret_on) {
    const float x = left + (text.empty() ? 0 : x_of(b_) - scroll_), m = (r.top + r.bottom) / 2;
    cv.fill({x, m - 12.5f, x + 2, m + 12.5f}, 0xFFFFFF);
  }
  if (mark) {
    const float x = r.right - 42, y = (r.top + r.bottom) / 2 - 12;
    cv.line({x + 4.8f, y + 12.6f}, {x + 9.6f, y + 17.4f}, 0x4ADE80, 1, 3);
    cv.line({x + 9.6f, y + 17.4f}, {x + 19.2f, y + 6.6f}, 0x4ADE80, 1, 3);
  }
}

size_t EditLine::step(size_t i, int dir) const {
  if (dir < 0) {
    if (i == 0) return 0;
    --i;
    if (i > 0 && IS_LOW_SURROGATE(text[i]) && IS_HIGH_SURROGATE(text[i - 1])) --i;
    return i;
  }
  if (i >= text.size()) return text.size();
  return std::min(text.size(), i + (IS_HIGH_SURROGATE(text[i]) ? 2 : 1));
}

size_t EditLine::word(size_t i, int dir) const {
  if (secret) return dir < 0 ? 0 : text.size();
  if (dir < 0) {
    while (i > 0 && !std::iswalnum(text[i - 1])) --i;
    while (i > 0 && std::iswalnum(text[i - 1])) --i;
  } else {
    while (i < text.size() && std::iswalnum(text[i])) ++i;
    while (i < text.size() && !std::iswalnum(text[i])) ++i;
  }
  return i;
}

void EditLine::replace(const std::wstring& with) {
  undo_ = text;
  undo_at_ = b_;
  const size_t from = std::min(a_, b_), to = std::max(a_, b_);
  std::wstring in = with;
  const size_t left = text.size() - (to - from);
  if (left + in.size() > limit) {
    in.resize(limit > left ? limit - left : 0);
    if (!in.empty() && IS_HIGH_SURROGATE(in.back())) in.pop_back();
  }
  text.replace(from, to - from, in);
  a_ = b_ = from + in.size();
}

bool EditLine::key(HWND hwnd, WPARAM vk, bool* changed) {
  const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0;
  a_ = std::min(a_, text.size());
  b_ = std::min(b_, text.size());
  auto go = [&](size_t to) {
    b_ = to;
    if (!shift) a_ = b_;
    return true;
  };
  auto cut = [&](size_t to) {
    if (a_ == b_) b_ = to;
    if (a_ != b_) { replace(L""); *changed = true; }
    return true;
  };
  switch (vk) {
    case VK_LEFT: return go(!shift && a_ != b_ ? std::min(a_, b_) : ctrl ? word(b_, -1) : step(b_, -1));
    case VK_RIGHT: return go(!shift && a_ != b_ ? std::max(a_, b_) : ctrl ? word(b_, 1) : step(b_, 1));
    case VK_HOME: return go(0);
    case VK_END: return go(text.size());
    case VK_BACK: return cut(ctrl ? word(b_, -1) : step(b_, -1));
    case VK_DELETE:
      if (shift && !secret) break;  // the old way to cut
      return cut(ctrl ? word(b_, 1) : step(b_, 1));
    default: break;
  }
  const WPARAM act = vk == VK_DELETE ? 'X' : vk == VK_INSERT && shift ? 'V' : ctrl ? vk : 0;
  switch (act) {
    case 'A': select_all(); return true;
    case 'C':
    case 'X':
      if (a_ == b_ || secret) return true;
      put_on_clipboard(hwnd, text.substr(std::min(a_, b_), std::max(a_, b_) - std::min(a_, b_)));
      if (act == 'X') { replace(L""); *changed = true; }
      return true;
    case 'V':
      if (auto s = from_clipboard(hwnd); !s.empty()) { replace(s); *changed = true; }
      return true;
    case 'Z':
      std::swap(undo_, text);
      std::swap(undo_at_, b_);
      a_ = b_ = std::min(b_, text.size());
      *changed = true;
      return true;
    default: return false;
  }
}

bool EditLine::character(wchar_t c, bool* changed) {
  if (c < 32 || c == 127) return false;  // keys, not letters
  a_ = std::min(a_, text.size());
  b_ = std::min(b_, text.size());
  replace(std::wstring(1, c));
  *changed = true;
  return true;
}

void EditLine::mouse_down(float x, bool extend) {
  b_ = at(x);
  if (!extend) a_ = b_;
}

void EditLine::mouse_drag(float x) { b_ = at(x); }

}  // namespace gl::ui
