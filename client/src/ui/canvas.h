#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "ui/backdrop.h"
#include "ui/gfx.h"
#include "ui/look.h"

namespace gl::ui {

constexpr UINT WM_DRAW_ON = WM_APP + 90;  // to a page in the window: draw yourself on this Canvas (LPARAM), once

// A Direct2D drawing surface for one window, with the bits every custom
// screen needs: rounded boxes, trimmed text, pictures from disk (cached),
// and click targets recorded while drawing so hit-testing matches the paint.
class Canvas {
 public:
  struct Hit {
    D2D1_RECT_F r;
    int id;
    int arg;
  };

  bool begin(HWND hwnd);  // false if there's nothing to draw on
  void end();             // recreates the target next time if the device was lost
  // With a theme, what's drawn lies on a sheet of its own in front of the theme's picture. A new picture then only
  // needs this, not everything drawn again. Nothing happens without a theme.
  void show_picture();
  // The same as soon as there's nothing better to do: Windows hands out the mouse and the keyboard before drawing.
  // Start WM_PAINT with "if (cv_.painted_picture()) return 0;": true when only the picture had to be drawn.
  void picture_soon();
  bool painted_picture();

  // Going to another page. hold(): what's on the sheet now is the page you leave, and stays; what's drawn from then on is the
  // new one. The theme's video says where each of them shows and what passes in front (Backdrop::play). let_go(): it's there.
  struct Way {
    themes::Move how;                     // a copy: the theme can change in the meantime
    float head = 0;                       // the header: always on top, never moves
    int no = 0;                           // Backdrop::play's number for it
    bool back = false;                    // the big one flies back to its small place
    D2D1_RECT_F small{}, big{};           // what you clicked, and what it becomes. Empty: nothing flies
  };
  bool hold();
  void let_go();
  bool holding() const { return (bool)held_; }
  Way way;
  ID2D1BitmapRenderTarget* held() const { return held_.Get(); }
  ID2D1BitmapRenderTarget* sheet() const { return layered_ ? sheet_.Get() : nullptr; }
  // The next begin() draws on somebody else's sheet instead, at x, y and w x h large: a page inside a window, as a part of it.
  void lend(ID2D1RenderTarget* on, float x, float y, float w, float h) { lent_ = on, lent_at_ = {x, y, x + w, y + h}; }
  // Draw on something else that is already being drawn on, w x h large. forget() before it goes away.
  void begin_on(ID2D1RenderTarget* rt, float w, float h);
  void end_on();
  void forget();
  void set_family(const std::wstring& f) { if (f != family_) { family_ = f; formats_.clear(); } }
  void resize(UINT w, UINT h);
  float width() const { return w_; }
  float height() const { return h_; }
  ID2D1RenderTarget* rt() { return rt_.Get(); }

  void clear(UINT32 c);
  // With a theme, the app's own colours become the theme's, and a solid box shows its picture a little: never what's under it.
  void fill(D2D1_RECT_F r, UINT32 c, float a = 1.f, float radius = 0);
  void stroke(D2D1_RECT_F r, UINT32 c, float a = 1.f, float radius = 0, float width = 1.f);
  void line(D2D1_POINT_2F p0, D2D1_POINT_2F p1, UINT32 c, float a = 1.f, float width = 1.f);
  void circle(D2D1_POINT_2F c, float r, UINT32 col, float a = 1.f);
  // Vertical fade from `top_a` to `bottom_a` of colour c (for text over pictures).
  // radius: its lower corners are round, like the picture it lies on.
  void fade(D2D1_RECT_F r, UINT32 c, float top_a, float bottom_a, float radius = 0);
  void hgrad(D2D1_RECT_F r, UINT32 a, UINT32 b, float alpha = 1.f, float radius = 0);
  // One line, trimmed with an ellipsis, vertically centred in r.
  void text(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, float a = 1.f,
            DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING);
  // Wrapping text, top-aligned.
  void para(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, float a = 1.f,
            DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING);
  float para_height(const std::wstring& s, float width, float size);  // how tall para() will be
  float text_width(const std::wstring& s, float size, DWRITE_FONT_WEIGHT w = DWRITE_FONT_WEIGHT_NORMAL);

  // A small label in a frame, like LAN next to a video. Returns its width.
  float tag(float x, float mid_y, const std::wstring& s, UINT32 c, bool filled = false);

  // Picture from a file, scaled to cover r (cropped), rounded corners. False if it can't load.
  bool picture(const std::filesystem::path& file, D2D1_RECT_F r, float radius = 0, float opacity = 1.f);
  // A picture from memory (blue, green, red, unused). `id` is its own forever: it's kept under that.
  bool pixels(unsigned long long id, int w, int h, const unsigned char* bgra, D2D1_RECT_F r, float radius = 0, float opacity = 1.f,
              const D2D1_RECT_F* piece = nullptr);  // piece: only this part of it, 0..1 each way
  void forget_pictures() { pics_.clear(); mem_.clear(); }

  // Click targets, rebuilt every paint.
  void hit(D2D1_RECT_F r, int id, int arg = 0) { hits_.push_back({r, id, arg}); }
  const Hit* hit_at(float x, float y) const;
  const std::vector<Hit>& hits() const { return hits_; }
  void push_clip(D2D1_RECT_F r) { rt_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); clip_ = r; clipped_ = true; }
  void pop_clip() { rt_->PopAxisAlignedClip(); clipped_ = false; }

  ID2D1SolidColorBrush* brush(UINT32 c, float a);  // the same one each time, in this colour
  IDWriteTextFormat* format(float size, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT al, bool wrap);

 private:
  void draw_way(const Backdrop::View& v, D2D1_RECT_F window, D2D1_RECT_F cover);
  Microsoft::WRL::ComPtr<ID2D1Bitmap> melt(ID2D1Bitmap* from, D2D1_RECT_F r);
  ID2D1Bitmap* load(const std::filesystem::path& file);
  ID2D1SolidColorBrush* ink(UINT32 c, float a);  // exactly this colour
  UINT32 of_theme(UINT32 c, Paint what) const { return layered_ ? themed(c, what) : c; }  // the first setup always keeps its own colours
  void plain_fill(D2D1_RECT_F r, ID2D1Brush* b, float radius);
  bool cover(ID2D1Bitmap* b, D2D1_RECT_F r, float radius, float opacity, const D2D1_RECT_F* piece = nullptr);

  HWND hwnd_ = nullptr;
  Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> win_;  // the window's own
  Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> sheet_;  // with a theme: the page, without what's behind it
  Microsoft::WRL::ComPtr<ID2D1DeviceContext> glass_;       // the same one, for boxes that cover
  Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> held_;   // the page you leave
  Microsoft::WRL::ComPtr<ID2D1Bitmap> before_, before_soft_, leaving_, coming_;  // the picture as it was, and the masks
  Microsoft::WRL::ComPtr<ID2D1Bitmap> small_melt_, big_melt_;  // what flies, very soft: its words melt away before the new ones come
  Microsoft::WRL::ComPtr<ID2D1RenderTarget> lent_;
  D2D1_RECT_F lent_at_{};
  Microsoft::WRL::ComPtr<ID2D1Bitmap> sharp_, soft_;       // the theme's picture on this window's device
  unsigned long long picture_ = 0;
  int64_t began_us_ = 0;     // drawing
  bool at_once_ = false;
  bool layered_ = false;
  Microsoft::WRL::ComPtr<ID2D1RenderTarget> rt_;       // what's drawn on now
  std::wstring family_ = L"Segoe UI";
  Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
  Microsoft::WRL::ComPtr<IWICImagingFactory> wic_;
  std::map<std::wstring, Microsoft::WRL::ComPtr<IDWriteTextFormat>> formats_;
  struct Pic { Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp; bool failed = false; };
  std::map<std::wstring, Pic> pics_;
  std::map<unsigned long long, Microsoft::WRL::ComPtr<ID2D1Bitmap>> mem_;  // the ones from memory
  std::vector<Hit> hits_;
  float w_ = 0, h_ = 0;
  D2D1_RECT_F clip_{};
  bool clipped_ = false;
};

inline D2D1_RECT_F rect(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
inline bool inside(D2D1_RECT_F r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

}  // namespace gl::ui
