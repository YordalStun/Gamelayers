#include "ui/gfx.h"
#include <shellscalingapi.h>
#include <algorithm>
#include <cstring>

namespace gl::ui {

ID2D1Factory* d2d() {
  static ID2D1Factory* f = [] {
    ID2D1Factory* p = nullptr;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void**>(&p));
    return p;
  }();
  return f;
}

IDWriteFactory* dwrite() {
  static IDWriteFactory* f = [] {
    IDWriteFactory* p = nullptr;
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&p));
    return p;
  }();
  return f;
}

RECT middle_of(const RECT& in, int w, int h) {
  const int iw = in.right - in.left, ih = in.bottom - in.top;
  w = std::min(w, iw * 94 / 100);
  h = std::min(h, ih * 94 / 100);
  const int x = in.left + (iw - w) / 2, y = in.top + (ih - h) / 2;
  return {x, y, x + w, y + h};
}

void put_in_middle(HWND h, int w, int height) {
  POINT p{};
  GetCursorPos(&p);
  const HMONITOR mon = MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi{sizeof(mi)};
  if (!h || !GetMonitorInfoW(mon, &mi)) return;
  UINT dx = 96, dy = 96;
  if (FAILED(GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy))) dx = 96;
  const RECT r = middle_of(mi.rcWork, MulDiv(w, (int)dx, 96), MulDiv(height, (int)dx, 96));
  // Twice: on a screen with another scale, the first one makes Windows ask for another size.
  for (int i = 0; i < 2; ++i) SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static ComPtr<ID2D1PathGeometry> tri(float x1, float y1, float x2, float y2, float x3, float y3) {
  ComPtr<ID2D1PathGeometry> g;
  d2d()->CreatePathGeometry(&g);
  ComPtr<ID2D1GeometrySink> s;
  g->Open(&s);
  s->BeginFigure({x1, y1}, D2D1_FIGURE_BEGIN_FILLED);
  s->AddLine({x2, y2});
  s->AddLine({x3, y3});
  s->EndFigure(D2D1_FIGURE_END_CLOSED);
  s->Close();
  return g;
}

static ComPtr<ID2D1LinearGradientBrush> grad(ID2D1RenderTarget* rt, UINT32 a, UINT32 b, D2D1_POINT_2F p0, D2D1_POINT_2F p1,
                                             float opacity) {
  D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(a)}, {1.f, rgb(b)}};
  ComPtr<ID2D1GradientStopCollection> coll;
  rt->CreateGradientStopCollection(st, 2, &coll);
  ComPtr<ID2D1LinearGradientBrush> br;
  rt->CreateLinearGradientBrush({p0, p1}, D2D1::BrushProperties(opacity), coll.Get(), &br);
  return br;
}

void draw_mark(ID2D1RenderTarget* rt, D2D1_RECT_F box, float opacity, bool small_variant) {
  const float s = (box.right - box.left) / 96.f;
  D2D1_MATRIX_3X2_F old;
  rt->GetTransform(&old);
  rt->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(box.left, box.top) * old);
  ComPtr<ID2D1StrokeStyle> round;
  D2D1_STROKE_STYLE_PROPERTIES sp{};
  sp.lineJoin = D2D1_LINE_JOIN_ROUND;
  d2d()->CreateStrokeStyle(sp, nullptr, 0, &round);
  auto outer_br = grad(rt, kCyan, kViolet, {0, 0}, {96, 96}, opacity);
  auto inner_br = grad(rt, kPink, kGold, {30, 30}, {60, 66}, opacity);
  if (small_variant) {
    auto o = tri(20, 12, 82.4f, 48, 20, 84);
    rt->FillGeometry(o.Get(), outer_br.Get());
    rt->DrawGeometry(o.Get(), outer_br.Get(), 8, round.Get());
    auto i = tri(32.5f, 33.6f, 57.4f, 48, 32.5f, 62.4f);
    rt->FillGeometry(i.Get(), inner_br.Get());
  } else {
    auto o = tri(24, 18, 76, 48, 24, 78);
    rt->FillGeometry(o.Get(), outer_br.Get());
    rt->DrawGeometry(o.Get(), outer_br.Get(), 6, round.Get());
    ComPtr<ID2D1SolidColorBrush> dark;
    rt->CreateSolidColorBrush(rgb(0x0B0A1A, 0.45f * opacity), &dark);
    auto m = tri(30.2f, 28.8f, 63.5f, 48, 30.2f, 67.2f);
    rt->FillGeometry(m.Get(), dark.Get());
    rt->DrawGeometry(m.Get(), dark.Get(), 4, round.Get());
    auto i = tri(35.4f, 37.8f, 53.1f, 48, 35.4f, 58.2f);
    rt->FillGeometry(i.Get(), inner_br.Get());
    rt->DrawGeometry(i.Get(), inner_br.Get(), 3, round.Get());
  }
  rt->SetTransform(old);
}

void draw_text(ID2D1RenderTarget* rt, const std::wstring& s, D2D1_RECT_F box, float size, UINT32 color,
               DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT align, float alpha) {
  ComPtr<IDWriteTextFormat> tf;
  dwrite()->CreateTextFormat(L"Segoe UI", nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &tf);
  if (!tf) return;
  tf->SetTextAlignment(align);
  tf->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
  tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
  ComPtr<ID2D1SolidColorBrush> br;
  rt->CreateSolidColorBrush(rgb(color, alpha), &br);
  rt->DrawText(s.c_str(), (UINT32)s.size(), tf.Get(), box, br.Get(), text_colours(s));
}

HBITMAP render_dib(int w, int h, const std::function<void(ID2D1RenderTarget*)>& draw) {
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;  // top-down
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  HDC screen = GetDC(nullptr);
  HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HDC dc = CreateCompatibleDC(screen);
  ReleaseDC(nullptr, screen);
  HGDIOBJ old = SelectObject(dc, bmp);
  std::memset(bits, 0, (size_t)w * h * 4);
  D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
  ComPtr<ID2D1DCRenderTarget> rt;
  if (SUCCEEDED(d2d()->CreateDCRenderTarget(&p, &rt))) {
    RECT r{0, 0, w, h};
    rt->BindDC(dc, &r);
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    draw(rt.Get());
    rt->EndDraw();
  }
  SelectObject(dc, old);
  DeleteDC(dc);
  return bmp;
}

void present_layered(HWND hwnd, HBITMAP bmp, int x, int y, int w, int h, BYTE alpha) {
  HDC screen = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen);
  HGDIOBJ old = SelectObject(dc, bmp);
  POINT dst{x, y}, src{0, 0};
  SIZE sz{w, h};
  BLENDFUNCTION bf{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
  UpdateLayeredWindow(hwnd, screen, &dst, &sz, dc, &src, 0, &bf, ULW_ALPHA);
  SelectObject(dc, old);
  DeleteDC(dc);
  ReleaseDC(nullptr, screen);
}

static HICON icon_from(HBITMAP color, int size) {
  HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
  ICONINFO ii{TRUE, 0, 0, mask, color};
  HICON ic = CreateIconIndirect(&ii);
  DeleteObject(mask);
  DeleteObject(color);
  return ic;
}

HICON make_tray_icon(TrayState st, int size) {
  HBITMAP bmp = render_dib(size, size, [&](ID2D1RenderTarget* rt) {
    const float s = size / 96.f;
    ComPtr<ID2D1SolidColorBrush> tile;
    rt->CreateSolidColorBrush(rgb(0x141129, st == TrayState::Paused ? 0.6f : 1.f), &tile);
    rt->FillRoundedRectangle({{2 * s, 2 * s, 94 * s, 94 * s}, 18 * s, 18 * s}, tile.Get());
    draw_mark(rt, {0, 0, (float)size, (float)size}, st == TrayState::Paused ? 0.45f : 1.f, true);
    UINT32 dot = 0;
    switch (st) {
      case TrayState::Recording: dot = kRed; break;
      case TrayState::Working: dot = kBlue; break;
      case TrayState::Attention: dot = kGold; break;
      default: break;
    }
    if (dot) {
      ComPtr<ID2D1SolidColorBrush> ring, fill;
      rt->CreateSolidColorBrush(rgb(kNight), &ring);
      rt->CreateSolidColorBrush(rgb(dot), &fill);
      const float r = 20 * s, cx = 74 * s, cy = 74 * s;
      rt->FillEllipse({{cx, cy}, r + 4 * s, r + 4 * s}, ring.Get());
      rt->FillEllipse({{cx, cy}, r, r}, fill.Get());
    }
  });
  return icon_from(bmp, size);
}

HICON make_app_icon(int size) {
  HBITMAP bmp = render_dib(size, size, [&](ID2D1RenderTarget* rt) {
    const float s = size / 96.f;
    D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(0x1C1836)}, {1.f, rgb(kNight)}};
    ComPtr<ID2D1GradientStopCollection> coll;
    rt->CreateGradientStopCollection(st, 2, &coll);
    ComPtr<ID2D1LinearGradientBrush> bg;
    rt->CreateLinearGradientBrush({{0, 0}, {0, (float)size}}, coll.Get(), &bg);
    rt->FillRoundedRectangle({{4 * s, 4 * s, 92 * s, 92 * s}, 22 * s, 22 * s}, bg.Get());
    draw_mark(rt, {14 * s, 14 * s, 82 * s, 82 * s});
  });
  return icon_from(bmp, size);
}

}  // namespace gl::ui
