#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <functional>
#include <string>

namespace gl::ui {
using Microsoft::WRL::ComPtr;

// Brand colours (A4 logo).
constexpr UINT32 kCyan = 0x22D3EE, kViolet = 0xA855F7, kPink = 0xF472B6, kGold = 0xF59E0B;
constexpr UINT32 kNight = 0x0D0B1C, kPanel = 0x15122B, kPanel2 = 0x1C1836, kText = 0xECEAF6, kMuted = 0x9C97B8;
constexpr UINT32 kRed = 0xEF4444, kGreen = 0x22C55E, kBlue = 0x3B82F6;

inline D2D1_COLOR_F rgb(UINT32 c, float a = 1.f) {
  return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a);
}

ID2D1Factory* d2d();
IDWriteFactory* dwrite();

// Draw the logo mark (96x96 design units) into `box`. `tile` = rounded tile behind it.
void draw_mark(ID2D1RenderTarget* rt, D2D1_RECT_F box, float opacity = 1.f, bool small_variant = false);
void draw_text(ID2D1RenderTarget* rt, const std::wstring& s, D2D1_RECT_F box, float size, UINT32 color,
               DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
               float alpha = 1.f);

// Emoji people put in their names are drawn in colour. The app's own icons (gear, scissors, note) are
// characters too, but not that kind: they keep the colour they're given.
inline D2D1_DRAW_TEXT_OPTIONS text_colours(const std::wstring& s, D2D1_DRAW_TEXT_OPTIONS with = D2D1_DRAW_TEXT_OPTIONS_NONE) {
  for (wchar_t c : s)
    if ((c >= 0xD83C && c <= 0xD83E) || c == 0xFE0F) return static_cast<D2D1_DRAW_TEXT_OPTIONS>(with | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
  return with;
}

// Render into a premultiplied 32-bit DIB (for icons and layered windows).
HBITMAP render_dib(int w, int h, const std::function<void(ID2D1RenderTarget*)>& draw);
// Show a premultiplied DIB on a WS_EX_LAYERED window at (x,y) with overall alpha.
void present_layered(HWND hwnd, HBITMAP bmp, int x, int y, int w, int h, BYTE alpha);

// The middle of `in` (a screen without its taskbar) for a window of w x h, made smaller if it wouldn't fit.
RECT middle_of(const RECT& in, int w, int h);
// Puts a window in the middle of the screen the mouse is on, at a size that's right for that screen (w x h at 100%).
void put_in_middle(HWND h, int w, int height);

enum class TrayState { Idle, Recording, Working, Attention, Paused };
HICON make_tray_icon(TrayState s, int size);
HICON make_app_icon(int size);

}  // namespace gl::ui
