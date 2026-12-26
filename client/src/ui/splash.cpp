#include "ui/splash.h"
#include <algorithm>
#include <cmath>
#include "ui/gfx.h"
#include "ui/mark.h"
#include "ui/svg_path.h"

namespace gl::ui {
namespace {

float ease_out(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }

constexpr D2D1_RECT_F kCross{404, 12, 428, 36}, kAgain{124, 232, 216, 262}, kClose{224, 232, 316, 262};
constexpr float kLineL = 100, kLineR = 340;
constexpr UINT32 kSoft = 0xB4AFC8;

struct SplashState {
  std::wstring build;
  DWORD start = 0;
  int duration = 1800;
  int x = 0, y = 0;
  float scale = 1;
  SplashFilm film;
};

void paint_splash(HWND h, SplashState* s) {
  const float t = (GetTickCount() - s->start) / 1000.f;
  const float total = s->duration / 1000.f;
  float alpha = std::min(1.f, t / 0.25f);
  if (t > total - 0.35f) alpha = std::max(0.f, (total - t) / 0.35f);
  SplashView v;
  v.t = t;
  v.line = s->build;
  v.progress = t / std::max(0.1f, total - 0.4f);
  if (s->film) v.film = s->film(t);
  const int w = (int)(kSplashW * s->scale), hh = (int)(kSplashH * s->scale);
  HBITMAP bmp = render_dib(w, hh, [&](ID2D1RenderTarget* rt) { draw_splash(rt, v, s->scale); });
  present_layered(h, bmp, s->x, s->y, w, hh, (BYTE)(alpha * 255));
  DeleteObject(bmp);
}

LRESULT CALLBACK splash_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  auto* s = reinterpret_cast<SplashState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (m == WM_TIMER && s) {
    if (GetTickCount() - s->start >= (DWORD)s->duration) {
      DestroyWindow(h);
      return 0;
    }
    paint_splash(h, s);
    return 0;
  }
  if (m == WM_DESTROY && s) {
    delete s;
    SetWindowLongPtrW(h, GWLP_USERDATA, 0);
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

float splash_scale() {
  const UINT dpi = GetDpiForSystem();
  return std::clamp(dpi / 96.f, 1.f, 3.f);
}

int splash_button_at(const SplashView& v, float x, float y) {
  auto in = [&](const D2D1_RECT_F& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
  if (v.can_close && in(kCross)) return SPLASH_CLOSE;
  if (!v.trouble.empty() && in(kAgain)) return SPLASH_AGAIN;
  if (!v.trouble.empty() && in(kClose)) return SPLASH_CLOSE;
  return SPLASH_NONE;
}

namespace {

// How the tape falls: down in 0.38 s, two small bounces, and it lies still, a little askew.
struct Fall { float y = 0, turn = 0, squash = 1; };
Fall falling(float t) {
  constexpr float from = 190, g = 2600;
  const float hit = std::sqrt(2 * from / g);
  if (t < hit) return {-from + g * t * t / 2, -13 + 9 * t / hit, 1};
  float u = t - hit, up = g * hit * 0.3f, y = 0;
  const float turn = -3 - std::exp(-u * 7) * std::cos(u * 26) * 4.5f, squash = 1 - 0.075f * std::exp(-u * 22) * std::cos(u * 55);
  for (int i = 0; i < 3; ++i) {
    const float air = 2 * up / g;
    if (u < air) { y = -(up * u - g * u * u / 2); break; }
    u -= air;
    up *= 0.42f;
  }
  return {y, turn, squash};
}

// A leaf the tape makes jump. `at`: seconds since it was hit.
void draw_leaf(ID2D1RenderTarget* rt, const D2D1::Matrix3x2F& base, float x, float y, float turn, float size, UINT32 color, float at, float along, float high, float spin) {
  const float k = std::clamp(at / 0.42f, 0.f, 1.f), go = 1 - (1 - k) * (1 - k);
  rt->SetTransform(D2D1::Matrix3x2F::Scale(size, size) * D2D1::Matrix3x2F::Rotation(turn + spin * go) *
                   D2D1::Matrix3x2F::Translation(x + along * go, y - high * 4 * k * (1 - k)) * base);
  ComPtr<ID2D1SolidColorBrush> b;
  rt->CreateSolidColorBrush(rgb(color), &b);
  static const ComPtr<ID2D1PathGeometry> leaf = svg_path("M-11 0C-6 -7 4 -7 11 0C4 6 -6 6 -11 0Z");
  if (leaf) rt->FillGeometry(leaf.Get(), b.Get());
  b->SetColor(rgb(0, 0.33f));
  rt->DrawLine({-11, 0}, {11, 0}, b.Get(), 0.9f);
  rt->SetTransform(base);
}

void glow(ID2D1RenderTarget* rt, const D2D1_ELLIPSE& e, UINT32 c, float alpha) {  // brightest in the middle, nothing at the edge
  D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(c, alpha)}, {1.f, rgb(c, 0)}};
  ComPtr<ID2D1GradientStopCollection> coll;
  rt->CreateGradientStopCollection(st, 2, &coll);
  ComPtr<ID2D1RadialGradientBrush> b;
  if (coll) rt->CreateRadialGradientBrush({e.point, {0, 0}, e.radiusX, e.radiusY}, coll.Get(), &b);
  if (b) rt->FillEllipse(e, b.Get());
}

// The line that fills up, in the tape's own colours.
void draw_line(ID2D1RenderTarget* rt, const SplashView& v, float y, float alpha) {
  constexpr float L = kLineL, R = kLineR;
  auto across = [&](float from, float to, std::initializer_list<D2D1_GRADIENT_STOP> st) {
    ComPtr<ID2D1GradientStopCollection> coll;
    rt->CreateGradientStopCollection(st.begin(), (UINT32)st.size(), &coll);
    ComPtr<ID2D1LinearGradientBrush> b;
    rt->CreateLinearGradientBrush({{from, 0}, {to, 0}}, coll.Get(), &b);
    return b;
  };
  ComPtr<ID2D1SolidColorBrush> track;
  rt->CreateSolidColorBrush(rgb(0xFFFFFF, 0.14f * alpha), &track);
  rt->FillRoundedRectangle({{L, y, R, y + 4}, 2, 2}, track.Get());
  const float end = L + (R - L) * std::clamp(v.progress, 0.f, 1.f);
  if (end < L + 1) return;
  rt->FillRoundedRectangle({{L, y, end, y + 4}, 2, 2}, across(L, R, {{0.f, rgb(kTapeRed, alpha)}, {0.55f, rgb(kTapeOrange, alpha)}, {1.f, rgb(kTapeYellow, alpha)}}).Get());
  if (!v.working || end < L + 4) return;
  const float x = L - 40 + std::fmod(v.t, 2.2f) / 1.6f * (R - L + 80);  // a soft light runs along the filled part
  rt->FillRoundedRectangle({{L, y, end, y + 4}, 2, 2}, across(x - 36, x + 36, {{0.f, rgb(0xFFFFFF, 0)}, {0.5f, rgb(0xFFFFFF, 0.65f * alpha)}, {1.f, rgb(0xFFFFFF, 0)}}).Get());
}

}  // namespace

void draw_splash(ID2D1RenderTarget* rt, const SplashView& v, float scale) {
  const auto base = D2D1::Matrix3x2F::Scale(scale, scale);
  rt->SetTransform(base);
  const bool trouble = !v.trouble.empty();
  const float ta = ease_out((v.t - 0.35f) / 0.4f);
  const auto mid = DWRITE_TEXT_ALIGNMENT_CENTER;
  ComPtr<ID2D1SolidColorBrush> bg, border;
  rt->CreateSolidColorBrush(rgb(kNight, v.film ? 1.f : 0.98f), &bg);
  rt->CreateSolidColorBrush(rgb(0xFFFFFF, 0.09f), &border);
  const D2D1_ROUNDED_RECT rr{{0.5f, 0.5f, kSplashW - 0.5f, kSplashH - 0.5f}, 18, 18};
  rt->FillRoundedRectangle(rr, bg.Get());
  if (v.film && !trouble) {
    // The tape landing in the moss, out of the first setup's film.
    ComPtr<ID2D1Bitmap> pic;
    rt->CreateBitmap({kFilmW, kFilmH}, v.film, kFilmW * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &pic);
    ComPtr<ID2D1BitmapBrush> b;
    if (pic) rt->CreateBitmapBrush(pic.Get(), D2D1::BitmapBrushProperties(), D2D1::BrushProperties(1, D2D1::Matrix3x2F::Scale((float)kSplashW / kFilmW, (float)kSplashH / kFilmH)), &b);
    if (b) rt->FillRoundedRectangle(rr, b.Get());
    D2D1_GRADIENT_STOP st[3] = {{0.f, rgb(0x080806, 0)}, {0.58f, rgb(0x080806, 0.78f)}, {1.f, rgb(0x080806, 0.94f)}};
    ComPtr<ID2D1GradientStopCollection> coll;
    rt->CreateGradientStopCollection(st, 3, &coll);
    ComPtr<ID2D1LinearGradientBrush> dim;
    rt->CreateLinearGradientBrush({{0, kSplashH - 115.f}, {0, (float)kSplashH}}, coll.Get(), &dim);
    if (dim) rt->FillRoundedRectangle(rr, dim.Get());
    draw_text(rt, v.line, {20, 224, kSplashW - 20.f, 244}, 13, 0xF3ECDA, DWRITE_FONT_WEIGHT_NORMAL, mid, ta);
    draw_line(rt, v, 254, ta);
  } else if (trouble) {
    rt->SetTransform(D2D1::Matrix3x2F::Scale(1.48f, 1.48f) * D2D1::Matrix3x2F::Translation(220, 61.5f) * base);
    draw_tape(rt, {0.55f, 0, true}, 0.92f);
    rt->SetTransform(base);
    draw_text(rt, v.line, {0, 150, (float)kSplashW, 182}, 20, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD, mid, ta);
    ComPtr<IDWriteTextFormat> tf;
    dwrite()->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13, L"en-us", &tf);
    ComPtr<ID2D1SolidColorBrush> br;
    rt->CreateSolidColorBrush(rgb(kSoft, ta), &br);
    if (tf) {
      tf->SetTextAlignment(mid);
      rt->DrawText(v.trouble.c_str(), (UINT32)v.trouble.size(), tf.Get(), {40, 184, kSplashW - 40.f, 226}, br.Get());
    }
    auto button = [&](const D2D1_RECT_F& r, const wchar_t* t, bool main, bool hov) {
      const D2D1_ROUNDED_RECT b{r, 15, 15};
      if (main) {
        ComPtr<ID2D1SolidColorBrush> f;
        rt->CreateSolidColorBrush(rgb(hov ? 0xF5C654 : kTapeYellow), &f);
        rt->FillRoundedRectangle(b, f.Get());
      } else {
        ComPtr<ID2D1SolidColorBrush> f, e;
        rt->CreateSolidColorBrush(rgb(hov ? kPanel2 : kPanel), &f);
        rt->CreateSolidColorBrush(rgb(0xFFFFFF, hov ? 0.2f : 0.1f), &e);
        rt->FillRoundedRectangle(b, f.Get());
        rt->DrawRoundedRectangle(b, e.Get(), 1);
      }
      draw_text(rt, t, r, 13, main ? kTapeInk : kText, main ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, mid);
    };
    button(kAgain, L"Try again", true, v.hover == SPLASH_AGAIN);
    button(kClose, L"Close", false, v.hover == SPLASH_CLOSE);
  } else {
    glow(rt, {{220, 100}, 200, 98}, 0x8A5A2E, 0.26f);
    const Fall f = falling(v.t);
    const float near_ = std::clamp(1 + f.y / 190, 0.f, 1.f);  // the shadow closes in as it comes down
    glow(rt, {{220, 183}, 104 * (0.4f + 0.6f * near_), 9}, 0x000000, 0.8f * near_);
    // The tape winds from one reel to the other as far as it is.
    Tape tape;
    tape.wound = std::clamp(v.progress, 0.f, 1.f);
    tape.turn = v.t * 150;
    rt->SetTransform(D2D1::Matrix3x2F::Scale(2.08f * (2 - f.squash), 2.08f * f.squash) * D2D1::Matrix3x2F::Rotation(f.turn) *
                     D2D1::Matrix3x2F::Translation(220, 106.5f + f.y) * base);
    draw_tape(rt, tape);
    rt->SetTransform(base);
    const float hit = v.t - 0.38f;
    draw_leaf(rt, base, 140, 181, -14, 1, 0xB0823F, hit, -34, 30, -170);
    draw_leaf(rt, base, 288, 183, 12, 1, 0x7F8D3C, hit, 42, 38, 205);
    draw_leaf(rt, base, 206, 188, 6, 0.7f, 0x8B5A34, 0, 0, 0, 0);
    draw_text(rt, v.line, {20, 212, kSplashW - 20.f, 232}, 13, kSoft, DWRITE_FONT_WEIGHT_NORMAL, mid, ta);
    draw_line(rt, v, 246, ta);
  }
  rt->DrawRoundedRectangle(rr, border.Get(), 1);
  if (v.can_close) {
    const bool hov = v.hover == SPLASH_CLOSE && !trouble;
    ComPtr<ID2D1SolidColorBrush> x;
    rt->CreateSolidColorBrush(rgb(hov ? kText : kMuted, hov ? 1.f : 0.7f * ta), &x);
    const float a = (kCross.left + kCross.right) / 2, b = (kCross.top + kCross.bottom) / 2;
    rt->DrawLine({a - 5, b - 5}, {a + 5, b + 5}, x.Get(), 1.4f);
    rt->DrawLine({a - 5, b + 5}, {a + 5, b - 5}, x.Get(), 1.4f);
  }
  rt->SetTransform(D2D1::Matrix3x2F::Identity());
}

void show_splash(HINSTANCE inst, const std::wstring& build_text, SplashFilm film, int duration_ms) {
  static bool reg = false;
  if (!reg) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = splash_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"LobbyTapesSplash";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    reg = true;
  }
  const float scale = splash_scale();
  const int w = (int)(kSplashW * scale), hh = (int)(kSplashH * scale);
  auto* s = new SplashState{build_text, GetTickCount(), duration_ms, 0, 0, scale, std::move(film)};
  RECT wa{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  s->x = wa.left + (wa.right - wa.left - w) / 2;
  s->y = wa.top + (wa.bottom - wa.top - hh) / 2;
  HWND h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"LobbyTapesSplash", L"Lobby Tapes", WS_POPUP,
                           s->x, s->y, w, hh, nullptr, nullptr, inst, nullptr);
  if (!h) { delete s; return; }
  SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
  paint_splash(h, s);
  ShowWindow(h, SW_SHOWNOACTIVATE);
  SetTimer(h, 1, 16, nullptr);
}

}  // namespace gl::ui
