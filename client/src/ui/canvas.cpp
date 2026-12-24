#include "ui/canvas.h"
#include <objbase.h>
#include <algorithm>
#include <cmath>
#include <format>

namespace gl::ui {
using Microsoft::WRL::ComPtr;

bool Canvas::begin(HWND hwnd) {
  hwnd_ = hwnd;
  RECT rc;
  GetClientRect(hwnd, &rc);
  if (rc.right <= 0 || rc.bottom <= 0) return false;
  if (!win_) {
    D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties();
    if (FAILED(d2d()->CreateHwndRenderTarget(p, D2D1::HwndRenderTargetProperties(hwnd, {(UINT)rc.right, (UINT)rc.bottom}), &win_)))
      return false;
    rt_ = win_;
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    pics_.clear();
    mem_.clear();
    brush_.Reset();
  }
  const UINT dpi = GetDpiForWindow(hwnd);
  rt_->SetDpi((float)dpi, (float)dpi);
  auto sz = rt_->GetSize();
  w_ = sz.width;
  h_ = sz.height;
  hits_.clear();
  rt_->BeginDraw();
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

void Canvas::end() {
  if (!rt_) return;
  if (clipped_) pop_clip();
  if (rt_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
    win_.Reset();
    forget();
  }
}

void Canvas::begin_on(ID2D1RenderTarget* rt, float w, float h) {
  if (rt != rt_.Get()) {
    forget();
    rt_ = rt;
  }
  w_ = w;
  h_ = h;
  hits_.clear();
}

void Canvas::end_on() {
  if (clipped_) pop_clip();
}

void Canvas::forget() {
  rt_.Reset();
  brush_.Reset();
  pics_.clear();
  mem_.clear();
}

void Canvas::resize(UINT w, UINT h) {
  if (win_) win_->Resize({w, h});
}

ID2D1SolidColorBrush* Canvas::brush(UINT32 c, float a) {
  if (!brush_) rt_->CreateSolidColorBrush(rgb(c, a), &brush_);
  brush_->SetColor(rgb(c, a));
  return brush_.Get();
}

void Canvas::clear(UINT32 c) { rt_->Clear(rgb(c)); }

void Canvas::fill(D2D1_RECT_F r, UINT32 c, float a, float radius) {
  if (radius > 0) rt_->FillRoundedRectangle({r, radius, radius}, brush(c, a));
  else rt_->FillRectangle(r, brush(c, a));
}

void Canvas::stroke(D2D1_RECT_F r, UINT32 c, float a, float radius, float width) {
  const float h = width / 2;
  D2D1_RECT_F in{r.left + h, r.top + h, r.right - h, r.bottom - h};
  if (radius > 0) rt_->DrawRoundedRectangle({in, radius, radius}, brush(c, a), width);
  else rt_->DrawRectangle(in, brush(c, a), width);
}

void Canvas::line(D2D1_POINT_2F p0, D2D1_POINT_2F p1, UINT32 c, float a, float width) {
  rt_->DrawLine(p0, p1, brush(c, a), width);
}

void Canvas::circle(D2D1_POINT_2F c, float r, UINT32 col, float a) { rt_->FillEllipse({c, r, r}, brush(col, a)); }

void Canvas::fade(D2D1_RECT_F r, UINT32 c, float top_a, float bottom_a) {
  D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(c, top_a)}, {1.f, rgb(c, bottom_a)}};
  ComPtr<ID2D1GradientStopCollection> coll;
  rt_->CreateGradientStopCollection(st, 2, &coll);
  ComPtr<ID2D1LinearGradientBrush> br;
  rt_->CreateLinearGradientBrush({{0, r.top}, {0, r.bottom}}, coll.Get(), &br);
  rt_->FillRectangle(r, br.Get());
}

void Canvas::hgrad(D2D1_RECT_F r, UINT32 a, UINT32 b, float alpha, float radius) {
  D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(a, alpha)}, {1.f, rgb(b, alpha)}};
  ComPtr<ID2D1GradientStopCollection> coll;
  rt_->CreateGradientStopCollection(st, 2, &coll);
  ComPtr<ID2D1LinearGradientBrush> br;
  rt_->CreateLinearGradientBrush({{r.left, 0}, {r.right, 0}}, coll.Get(), &br);
  if (radius > 0) rt_->FillRoundedRectangle({r, radius, radius}, br.Get());
  else rt_->FillRectangle(r, br.Get());
}

IDWriteTextFormat* Canvas::format(float size, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT al, bool wrap) {
  auto key = std::format(L"{}|{}|{}|{}", size, (int)w, (int)al, wrap);
  auto& f = formats_[key];
  if (!f) {
    dwrite()->CreateTextFormat(family_.c_str(), nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                               L"", &f);
    if (!f) return nullptr;
    f->SetTextAlignment(al);
    if (!wrap) {
      f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
      f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
      ComPtr<IDWriteInlineObject> ell;
      dwrite()->CreateEllipsisTrimmingSign(f.Get(), &ell);
      f->SetTrimming(&t, ell.Get());
    }
  }
  return f.Get();
}

void Canvas::text(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, float a, DWRITE_FONT_WEIGHT w,
                  DWRITE_TEXT_ALIGNMENT al) {
  if (s.empty()) return;
  if (auto* f = format(size, w, al, false))
    rt_->DrawText(s.c_str(), (UINT32)s.size(), f, r, brush(c, a), text_colours(s, D2D1_DRAW_TEXT_OPTIONS_CLIP));
}

void Canvas::para(const std::wstring& s, D2D1_RECT_F r, float size, UINT32 c, float a, DWRITE_TEXT_ALIGNMENT al) {
  if (s.empty()) return;
  if (auto* f = format(size, DWRITE_FONT_WEIGHT_NORMAL, al, true))
    rt_->DrawText(s.c_str(), (UINT32)s.size(), f, r, brush(c, a), text_colours(s, D2D1_DRAW_TEXT_OPTIONS_CLIP));
}

float Canvas::para_height(const std::wstring& s, float width, float size) {
  auto* f = format(size, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, true);
  ComPtr<IDWriteTextLayout> lay;
  if (s.empty() || !f || FAILED(dwrite()->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, std::max(1.f, width), 4000, &lay))) return 0;
  DWRITE_TEXT_METRICS m{};
  lay->GetMetrics(&m);
  return std::ceil(m.height);
}

float Canvas::tag(float x, float mid_y, const std::wstring& s, UINT32 c, bool filled) {
  const float w = std::ceil(text_width(s, 10.5f, DWRITE_FONT_WEIGHT_BOLD)) + 12;
  const D2D1_RECT_F r{x, mid_y - 8, x + w, mid_y + 8};
  if (filled) fill(r, 0x000000, 0.72f, 5);
  fill(r, c, 0.14f, 5);
  stroke(r, c, 0.65f, 5);
  text(s, {r.left, r.top - 0.5f, r.right, r.bottom - 0.5f}, 10.5f, c, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  return w;
}

float Canvas::text_width(const std::wstring& s, float size, DWRITE_FONT_WEIGHT w) {
  auto* f = format(size, w, DWRITE_TEXT_ALIGNMENT_LEADING, false);
  ComPtr<IDWriteTextLayout> lay;
  if (!f || FAILED(dwrite()->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, 4000, 100, &lay))) return 0;
  DWRITE_TEXT_METRICS m{};
  lay->GetMetrics(&m);
  return m.widthIncludingTrailingWhitespace;
}

ID2D1Bitmap* Canvas::load(const std::filesystem::path& file) {
  auto& p = pics_[file.wstring()];
  if (p.bmp) return p.bmp.Get();
  if (p.failed) return nullptr;
  p.failed = true;  // until it works: don't retry every paint
  if (!wic_ && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_))))
    return nullptr;
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> fr;
  ComPtr<IWICFormatConverter> conv;
  if (FAILED(wic_->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) ||
      FAILED(dec->GetFrame(0, &fr)) || FAILED(wic_->CreateFormatConverter(&conv)) ||
      FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                              WICBitmapPaletteTypeMedianCut)) ||
      FAILED(rt_->CreateBitmapFromWicBitmap(conv.Get(), nullptr, &p.bmp)))
    return nullptr;
  p.failed = false;
  return p.bmp.Get();
}

bool Canvas::picture(const std::filesystem::path& file, D2D1_RECT_F r, float radius, float opacity) {
  return cover(load(file), r, radius, opacity);
}

bool Canvas::pixels(unsigned long long id, int w, int h, const unsigned char* bgra, D2D1_RECT_F r, float radius, float opacity, const D2D1_RECT_F* piece) {
  if (mem_.size() > 300 && !mem_.contains(id)) mem_.clear();  // the ones on screen come back at once
  auto& b = mem_[id];
  if (!b) rt_->CreateBitmap({(UINT32)w, (UINT32)h}, bgra, (UINT32)w * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), &b);
  return cover(b.Get(), r, radius, opacity, piece);
}

bool Canvas::cover(ID2D1Bitmap* b, D2D1_RECT_F r, float radius, float opacity, const D2D1_RECT_F* piece) {
  if (!b) return false;
  auto sz = b->GetSize();
  const float rw = r.right - r.left, rh = r.bottom - r.top;
  if (sz.width <= 0 || sz.height <= 0 || rw <= 0 || rh <= 0) return false;
  // Cover: crop the source to the box's shape.
  const D2D1_RECT_F of = piece ? D2D1_RECT_F{piece->left * sz.width, piece->top * sz.height, piece->right * sz.width, piece->bottom * sz.height} : D2D1_RECT_F{0, 0, sz.width, sz.height};
  const float ow = of.right - of.left, oh = of.bottom - of.top;
  float sw = ow, sh = ow * rh / rw;
  if (sh > oh) { sh = oh; sw = oh * rw / rh; }
  D2D1_RECT_F src{of.left + (ow - sw) / 2, of.top + (oh - sh) / 2, of.left + (ow + sw) / 2, of.top + (oh + sh) / 2};
  if (radius <= 0) {
    rt_->DrawBitmap(b, r, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, src);
    return true;
  }
  ComPtr<ID2D1BitmapBrush> br;
  if (FAILED(rt_->CreateBitmapBrush(b, &br))) return false;
  const float sx = rw / sw, sy = rh / sh;
  br->SetTransform(D2D1::Matrix3x2F::Translation(-src.left, -src.top) * D2D1::Matrix3x2F::Scale(sx, sy) *
                   D2D1::Matrix3x2F::Translation(r.left, r.top));
  br->SetOpacity(opacity);
  br->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
  rt_->FillRoundedRectangle({r, radius, radius}, br.Get());
  return true;
}

const Canvas::Hit* Canvas::hit_at(float x, float y) const {
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
    if (inside(it->r, x, y)) return &*it;
  return nullptr;
}

}  // namespace gl::ui
