#include "ui/splash.h"
#include <algorithm>
#include <cmath>
#include "ui/gfx.h"

namespace gl::ui {
namespace {

float ease_out(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }

constexpr D2D1_RECT_F kCross{404, 12, 428, 36}, kAgain{124, 232, 216, 262}, kClose{224, 232, 316, 262};
constexpr float kLineL = 90, kLineR = 350;

struct SplashState {
  std::wstring build;
  DWORD start = 0;
  int duration = 1800;
  int x = 0, y = 0;
  float scale = 1;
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

void draw_splash(ID2D1RenderTarget* rt, const SplashView& v, float scale) {
  const auto base = D2D1::Matrix3x2F::Scale(scale, scale);
  rt->SetTransform(base);
  const bool trouble = !v.trouble.empty();
  ComPtr<ID2D1SolidColorBrush> bg, border;
  rt->CreateSolidColorBrush(rgb(kNight, 0.97f), &bg);
  rt->CreateSolidColorBrush(rgb(0xFFFFFF, 0.08f), &border);
  D2D1_ROUNDED_RECT rr{{0.5f, 0.5f, kSplashW - 0.5f, kSplashH - 0.5f}, 18, 18};
  rt->FillRoundedRectangle(rr, bg.Get());
  rt->DrawRoundedRectangle(rr, border.Get(), 1);
  // Logo: grows in, then the inner layer "lands" (the logo animation, short form).
  const float k = ease_out(v.t / 0.6f);
  const float size = 96 + 16 * k;
  const float cx = kSplashW / 2.f, cy = trouble ? 88.f : 104.f;
  rt->SetTransform(D2D1::Matrix3x2F::Rotation(-8 * (1 - k), {cx, cy}) * base);
  draw_mark(rt, {cx - size / 2, cy - size / 2, cx + size / 2, cy + size / 2}, trouble ? k * 0.55f : k);
  rt->SetTransform(base);
  const float ta = ease_out((v.t - 0.35f) / 0.4f);
  const auto mid = DWRITE_TEXT_ALIGNMENT_CENTER;
  if (trouble) {
    draw_text(rt, v.line, {0, 146, (float)kSplashW, 180}, 20, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD, mid, ta);
    ComPtr<IDWriteTextFormat> tf;
    dwrite()->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13, L"en-us", &tf);
    ComPtr<ID2D1SolidColorBrush> br;
    rt->CreateSolidColorBrush(rgb(kMuted, ta), &br);
    if (tf) {
      tf->SetTextAlignment(mid);
      rt->DrawText(v.trouble.c_str(), (UINT32)v.trouble.size(), tf.Get(), {40, 182, kSplashW - 40.f, 224}, br.Get());
    }
    auto button = [&](const D2D1_RECT_F& r, const wchar_t* t, bool main, bool hov) {
      const D2D1_ROUNDED_RECT b{r, 15, 15};
      if (main) {
        D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(kCyan, hov ? 1.f : 0.88f)}, {1.f, rgb(kViolet, hov ? 1.f : 0.88f)}};
        ComPtr<ID2D1GradientStopCollection> coll;
        rt->CreateGradientStopCollection(st, 2, &coll);
        ComPtr<ID2D1LinearGradientBrush> g;
        rt->CreateLinearGradientBrush({{r.left, 0}, {r.right, 0}}, coll.Get(), &g);
        rt->FillRoundedRectangle(b, g.Get());
      } else {
        ComPtr<ID2D1SolidColorBrush> f, e;
        rt->CreateSolidColorBrush(rgb(hov ? kPanel2 : kPanel), &f);
        rt->CreateSolidColorBrush(rgb(0xFFFFFF, hov ? 0.2f : 0.1f), &e);
        rt->FillRoundedRectangle(b, f.Get());
        rt->DrawRoundedRectangle(b, e.Get(), 1);
      }
      draw_text(rt, t, r, 13, main ? kNight : kText, main ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, mid);
    };
    button(kAgain, L"Try again", true, v.hover == SPLASH_AGAIN);
    button(kClose, L"Close", false, v.hover == SPLASH_CLOSE);
  } else {
    draw_text(rt, L"Lobby Tapes", {0, 172, (float)kSplashW, 210}, 28, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD, mid, ta);
    draw_text(rt, v.line, {0, 212, (float)kSplashW, 236}, 13, kMuted, DWRITE_FONT_WEIGHT_NORMAL, mid, ta);
    // Progress line in brand gradient.
    const float L = v.working ? kLineL : 120, R = v.working ? kLineR : 320;
    D2D1_GRADIENT_STOP st[3] = {{0.f, rgb(kCyan)}, {0.5f, rgb(kViolet)}, {1.f, rgb(kPink)}};
    ComPtr<ID2D1GradientStopCollection> coll;
    rt->CreateGradientStopCollection(st, 3, &coll);
    ComPtr<ID2D1LinearGradientBrush> line;
    rt->CreateLinearGradientBrush({{L, 0}, {R, 0}}, coll.Get(), &line);
    const float end = L + (R - L) * std::clamp(v.progress, 0.f, 1.f);
    if (v.working) {
      ComPtr<ID2D1SolidColorBrush> track;
      rt->CreateSolidColorBrush(rgb(0xFFFFFF, 0.08f * ta), &track);
      rt->FillRoundedRectangle({{L, 252, R, 255}, 1.5f, 1.5f}, track.Get());
    }
    rt->FillRoundedRectangle({{L, 252, end, 255}, 1.5f, 1.5f}, line.Get());
    if (v.working && end > L + 4) {
      // A soft light runs along the filled part.
      const float x = L - 40 + std::fmod(v.t, 2.2f) / 1.6f * (R - L + 80);
      D2D1_GRADIENT_STOP gl[3] = {{0.f, rgb(0xFFFFFF, 0)}, {0.5f, rgb(0xFFFFFF, 0.65f)}, {1.f, rgb(0xFFFFFF, 0)}};
      ComPtr<ID2D1GradientStopCollection> gc;
      rt->CreateGradientStopCollection(gl, 3, &gc);
      ComPtr<ID2D1LinearGradientBrush> glow;
      rt->CreateLinearGradientBrush({{x - 36, 0}, {x + 36, 0}}, gc.Get(), &glow);
      rt->FillRoundedRectangle({{L, 252, end, 255}, 1.5f, 1.5f}, glow.Get());
    }
  }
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

void show_splash(HINSTANCE inst, const std::wstring& build_text, int duration_ms) {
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
  auto* s = new SplashState{build_text, GetTickCount(), duration_ms, 0, 0, scale};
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
