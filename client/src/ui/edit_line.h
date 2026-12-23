#pragma once
#include <windows.h>
#include <string>
#include "ui/canvas.h"

namespace gl::ui {

// One line of text the user types, drawn by us (for windows where Windows' own box doesn't fit in:
// it would cut a hole in the moving picture). Mouse, keyboard, selection, clipboard and undo of one step.
class EditLine {
 public:
  std::wstring text;
  std::wstring hint;            // shown while it's empty
  bool secret = false;          // dots instead of letters, can't be copied
  size_t limit = 200;

  // In the canvas's own numbers. `mark`: a green tick at the end.
  void paint(Canvas& cv, D2D1_RECT_F r, bool focused, bool caret_on, bool mark = false);
  // True when it was for this box. *changed: the text is different now.
  bool key(HWND hwnd, WPARAM vk, bool* changed);
  bool character(wchar_t c, bool* changed);
  void mouse_down(float x, bool extend);   // canvas numbers, like paint
  void mouse_drag(float x);
  void double_click() { a_ = 0; b_ = text.size(); }
  void select_all() { double_click(); }
  void set(const std::wstring& s) { text = s; a_ = b_ = text.size(); scroll_ = 0; }

 private:
  std::wstring shown() const;
  float x_of(size_t i) const;             // from the start of the text
  size_t at(float x) const;
  void replace(const std::wstring& with);
  size_t step(size_t i, int dir) const;   // over one character, also a two-part one
  size_t word(size_t i, int dir) const;

  size_t a_ = 0, b_ = 0;        // selection: fixed end, moving end (the caret)
  float scroll_ = 0;            // how far long text has moved to the left
  D2D1_RECT_F r_{};
  std::wstring undo_;
  size_t undo_at_ = 0;
  IDWriteTextFormat* fmt_ = nullptr;
};

}  // namespace gl::ui
