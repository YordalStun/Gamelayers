#pragma once
#include <windows.h>
#include <d2d1.h>

namespace gl::ui {

// The logo: a worn cassette. It's drawn in three ways, because one can't work at every size: with the name on it, without,
// and for icons with every edge on a whole pixel. Colours and shapes: docs/brand/lobby-tapes/app/mark.py.
constexpr UINT32 kTapeCream = 0xF0E5CA, kTapeRed = 0xD1452A, kTapeOrange = 0xE27C2E, kTapeYellow = 0xE8B233, kTapeInk = 0x221C18;

struct Tape {
  float wound = 0.3f;     // 0: all of the tape on the left reel, 1: all of it on the right one
  float turn = 0;         // of the reels, in degrees
  bool tangled = false;   // some of it has come out: something went wrong
};
// The large one, 100 x 64 units with {0, 0} in the middle, where the render target's transform puts it.
void draw_tape(ID2D1RenderTarget* rt, const Tape& t = {}, float opacity = 1.f);

// The logo as wide as `box`, in the middle of its height. Which of the three depends on how many pixels that is.
void draw_mark(ID2D1RenderTarget* rt, D2D1_RECT_F box, float opacity = 1.f, float turn = 0);

// "Lobby Tapes" in marker pen, from `x` on, its capitals from `top` to `bottom`.
void draw_name(ID2D1RenderTarget* rt, float x, float top, float bottom, UINT32 color = kTapeCream, float alpha = 1.f);

// The triangle that plays something, in the middle of `box`.
void draw_play(ID2D1RenderTarget* rt, D2D1_RECT_F box, UINT32 color = kTapeCream, float alpha = 1.f);

}  // namespace gl::ui
