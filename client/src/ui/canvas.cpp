#include "ui/canvas.h"
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>
#include "ui/backdrop.h"

namespace gl::ui {
bool g_lab_wait = false;


static int64_t steady_us() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
using Microsoft::WRL::ComPtr;

bool Canvas::begin(HWND hwnd) {
  hwnd_ = hwnd;
  if (lent_) {
    rt_ = lent_;
    w_ = lent_at_.right - lent_at_.left, h_ = lent_at_.bottom - lent_at_.top;
    layered_ = palette().glass;
    glass_.Reset();
    rt_.As(&glass_);
    hits_.clear();
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(lent_at_.left, lent_at_.top));
    rt_->PushAxisAlignedClip({0, 0, w_, h_}, D2D1_ANTIALIAS_MODE_ALIASED);
    return true;
  }
  RECT rc;
  GetClientRect(hwnd, &rc);
  if (rc.right <= 0 || rc.bottom <= 0) return false;
  if (win_ && at_once_ != (palette().glass && !g_lab_wait)) win_.Reset(), let_go();
  if (!win_) {
    // A moving picture is handed over at once: waiting for the screen each time, for every page in the window, would hold up the mouse.
    at_once_ = palette().glass && !g_lab_wait;
    D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties();
    if (FAILED(d2d()->CreateHwndRenderTarget(p, D2D1::HwndRenderTargetProperties(hwnd, {(UINT)rc.right, (UINT)rc.bottom}, at_once_ ? D2D1_PRESENT_OPTIONS_IMMEDIATELY : D2D1_PRESENT_OPTIONS_NONE), &win_)))
      return false;
    win_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    pics_.clear();
    mem_.clear();
    brush_.Reset();
    sheet_.Reset();
    glass_.Reset();
    sharp_.Reset();
    soft_.Reset();
    picture_ = 0;
  }
  const UINT dpi = GetDpiForWindow(hwnd);
  win_->SetDpi((float)dpi, (float)dpi);
  auto sz = win_->GetSize();
  w_ = sz.width;
  h_ = sz.height;
  rt_ = win_;
  layered_ = palette().glass;
  if (layered_) {
    const D2D1_SIZE_U px = win_->GetPixelSize(), was = sheet_ ? sheet_->GetPixelSize() : D2D1_SIZE_U{};
    float dx = 0, dy = 0;
    if (sheet_) sheet_->GetDpi(&dx, &dy);
    if (!sheet_ || px.width != was.width || px.height != was.height || std::fabs(dx - (float)dpi) > 0.5f) {
      const D2D1_PIXEL_FORMAT see_through = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
      sheet_.Reset();
      glass_.Reset();
      if (SUCCEEDED(win_->CreateCompatibleRenderTarget(&sz, &px, &see_through, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &sheet_))) {
        sheet_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        sheet_.As(&glass_);
      }
    }
    if (sheet_) rt_ = sheet_;
    else layered_ = false;
  } else {
    sheet_.Reset();
    glass_.Reset();
    sharp_.Reset();
    soft_.Reset();
  }
  hits_.clear();
  began_us_ = steady_us();
  rt_->BeginDraw();
  rt_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

void Canvas::end() {
  if (!rt_) return;
  if (clipped_) pop_clip();
  if (lent_) {
    rt_->PopAxisAlignedClip();
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    lent_.Reset();
    glass_.Reset();
    layered_ = false;
    return;
  }
  if (rt_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
    win_.Reset();
    let_go();
    sheet_.Reset();
    glass_.Reset();
    layered_ = false;
    forget();
    return;
  }
  if (layered_) show_picture();
}

// One dot in the corner that has to be drawn again stands for "only the picture".
constexpr RECT kDot{0, 0, 1, 1};

void Canvas::picture_soon() {
  if (layered_ && hwnd_) InvalidateRect(hwnd_, &kDot, FALSE);
}

bool Canvas::painted_picture() {
  RECT r;
  if (!layered_ || !sheet_ || !win_ || !GetUpdateRect(hwnd_, &r, FALSE) || !EqualRect(&r, &kDot)) return false;
  ValidateRect(hwnd_, nullptr);
  began_us_ = steady_us();
  show_picture();
  return true;
}

void Canvas::show_picture() {
  if (!layered_ || !win_ || !sheet_) return;
  auto v = backdrop().view();
  if (v.way != way.no) v.masks = nullptr;  // still from another way
  if (held_ && v.masks && !leaving_) {  // the first picture of the way: it comes out of the one that was there
    before_ = std::exchange(sharp_, nullptr);
    before_soft_ = std::exchange(soft_, nullptr);
    picture_ = 0;
  }
  if (v.sharp && v.id != picture_) {
    auto give = [&](const look::Picture& p, ComPtr<ID2D1Bitmap>& to) {
      const D2D1_SIZE_U s{(UINT32)p.w, (UINT32)p.h}, had = to ? to->GetPixelSize() : D2D1_SIZE_U{};
      if (!to || had.width != s.width || had.height != s.height) {
        to.Reset();
        win_->CreateBitmap(s, p.px.data(), (UINT32)p.w * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)), &to);
      } else {
        to->CopyFromMemory(nullptr, p.px.data(), (UINT32)p.w * 4);
      }
    };
    give(*v.sharp, sharp_);
    if (v.soft) give(*v.soft, soft_);
    if (held_ && v.masks)
      for (auto [px, to] : {std::pair{&v.masks->leaving, std::addressof(leaving_)}, {&v.masks->coming, std::addressof(coming_)}}) {
        const D2D1_SIZE_U s{(UINT32)v.masks->w, (UINT32)v.masks->h}, had = *to ? (*to)->GetPixelSize() : D2D1_SIZE_U{};
        if (!*to || had.width != s.width || had.height != s.height) {
          to->Reset();
          win_->CreateBitmap(s, px->data(), s.width, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), to->GetAddressOf());
        } else {
          (*to)->CopyFromMemory(nullptr, px->data(), s.width);
        }
      }
    picture_ = v.id;
  }
  ComPtr<ID2D1Bitmap> sheet;
  if (FAILED((held_ && !(v.masks && leaving_) ? held_ : sheet_)->GetBitmap(&sheet))) return;  // until the way begins you see the page you leave

  // The picture belongs to the whole window; a page inside it shows its own part.
  const HWND top = GetAncestor(hwnd_, GA_ROOT);
  RECT all{};
  POINT at{};
  GetClientRect(top, &all);
  if (top != hwnd_) MapWindowPoints(hwnd_, top, &at, 1);
  const float k = 96.f / (float)GetDpiForWindow(hwnd_), W = all.right * k, H = all.bottom * k, ox = -at.x * k, oy = -at.y * k;
  const D2D1_RECT_F window{ox, oy, ox + W, oy + H};
  win_->BeginDraw();
  win_->SetTransform(D2D1::Matrix3x2F::Identity());
  win_->Clear(rgb(palette().c.night));
  auto put = [&](ID2D1Bitmap* b, float a) {
    if (!b || a <= 0) return;
    D2D1_RECT_F r = window;
    if (!v.cut) {  // it fills the window, never stretched
      const auto s = b->GetSize();
      const float z = std::max(W / s.width, H / s.height), w = s.width * z, h = s.height * z;
      r = {ox + (W - w) / 2, oy + (H - h) / 2, ox + (W + w) / 2, oy + (H + h) / 2};
    }
    win_->DrawBitmap(b, r, a, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
  };
  const bool going = held_ && v.masks && leaving_ && coming_ && sharp_;
  put(going ? before_.Get() : sharp_.Get(), 1);
  put(going ? before_soft_.Get() : soft_.Get(), 0.45f * (1 - v.lit));  // calmer behind words
  auto veil = [&](std::initializer_list<D2D1_GRADIENT_STOP> st, float a) {  // the night colour over it, more towards the bottom
    if (a <= 0) return;
    std::vector<D2D1_GRADIENT_STOP> s(st);
    for (auto& x : s) x.color = rgb(palette().c.night, x.color.a * a);
    ComPtr<ID2D1GradientStopCollection> coll;
    ComPtr<ID2D1LinearGradientBrush> br;
    if (FAILED(win_->CreateGradientStopCollection(s.data(), (UINT32)s.size(), &coll)) ||
        FAILED(win_->CreateLinearGradientBrush({{0, oy}, {0, oy + H}}, coll.Get(), &br))) return;
    win_->FillRectangle(window, br.Get());
  };
  veil({{0.f, {0, 0, 0, 0.50f}}, {0.45f, {0, 0, 0, 0.58f}}, {1.f, {0, 0, 0, 0.88f}}}, 1 - v.lit);
  veil({{0.f, {0, 0, 0, 0.f}}, {0.32f, {0, 0, 0, 0.f}}, {0.64f, {0, 0, 0, 0.62f}}, {1.f, {0, 0, 0, 0.92f}}}, v.lit);
  if (going) {
    const auto s = sharp_->GetSize();
    const float z = std::max(W / s.width, H / s.height), w = s.width * z, h = s.height * z;
    draw_way(v, window, {ox + (W - w) / 2, oy + (H - h) / 2, ox + (W + w) / 2, oy + (H + h) / 2});
  } else win_->DrawBitmap(sheet.Get(), D2D1_RECT_F{0, 0, w_, h_}, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
  if (win_->EndDraw() == (HRESULT)D2DERR_RECREATE_TARGET) {
    win_.Reset();
    let_go();
    sheet_.Reset();
    glass_.Reset();
    layered_ = false;
    forget();
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
  backdrop().drawn((double)(steady_us() - began_us_) / 1e6);
}

bool Canvas::hold() {
  if (!layered_ || !sheet_ || !win_) return false;
  let_go();
  held_ = std::exchange(sheet_, nullptr);
  glass_.Reset();
  return true;
}

void Canvas::let_go() {
  held_.Reset();
  before_.Reset();
  before_soft_.Reset();
  leaving_.Reset();
  coming_.Reset();
  small_melt_.Reset();
  big_melt_.Reset();
  way = {};
}

static float between(float x, float a, float b) { const float t = std::clamp((x - a) / (b - a), 0.f, 1.f); return t * t * (3 - 2 * t); }
static D2D1_RECT_F common(D2D1_RECT_F a, D2D1_RECT_F b) { return {std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)}; }
static bool some(D2D1_RECT_F r) { return r.right - r.left > 0.5f && r.bottom - r.top > 0.5f; }

// A part of a page, tiny: spread out again it's very soft.
ComPtr<ID2D1Bitmap> Canvas::melt(ID2D1Bitmap* from, D2D1_RECT_F r) {
  ComPtr<ID2D1Bitmap> b = from;
  D2D1_SIZE_F s{r.right - r.left, r.bottom - r.top};
  for (const float by : {4.f, 3.f, 2.f}) {
    s = {std::max(4.f, s.width / by), std::max(4.f, s.height / by)};
    const D2D1_SIZE_U px{(UINT32)std::ceil(s.width), (UINT32)std::ceil(s.height)};
    ComPtr<ID2D1BitmapRenderTarget> t;
    if (FAILED(win_->CreateCompatibleRenderTarget(D2D1_SIZE_F{(float)px.width, (float)px.height}, px, &t))) return b;
    s = {(float)px.width, (float)px.height};
    t->BeginDraw();
    t->Clear(D2D1::ColorF(0, 0, 0, 0));
    t->DrawBitmap(b.Get(), D2D1_RECT_F{0, 0, s.width, s.height}, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, r);
    ComPtr<ID2D1Bitmap> o;
    if (FAILED(t->EndDraw()) || FAILED(t->GetBitmap(&o))) return b;
    b = o;
    r = {0, 0, s.width, s.height};
  }
  return b;
}

void Canvas::draw_way(const Backdrop::View& v, D2D1_RECT_F window, D2D1_RECT_F cover) {
  const auto& how = way.how;
  const float W = window.right - window.left, H = window.bottom - window.top;
  win_->DrawBitmap(sharp_.Get(), cover, between(v.at * v.takes, -0.02f, 0.12f), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
  ComPtr<ID2D1Bitmap> old, now;
  if (FAILED(held_->GetBitmap(&old)) || FAILED(sheet_->GetBitmap(&now))) return;
  const bool flies = some(way.small) && some(way.big);
  const D2D1_RECT_F below{0, way.head, W, H};
  const auto edges = win_->GetAntialiasMode();

  // A page, where its mask lets it show. What flies on its own leaves an empty place in it.
  auto page = [&](ID2D1Bitmap* sheet, ID2D1Bitmap* mask, const themes::Pose& p, D2D1_RECT_F hole) {
    auto to = [&](D2D1_RECT_F r) {
      const float cx = p.x * W, cy = p.y * H;
      return D2D1_RECT_F{(r.left - cx) * p.scale + cx + p.dx * W, (r.top - cy) * p.scale + cy + p.dy * H, (r.right - cx) * p.scale + cx + p.dx * W, (r.bottom - cy) * p.scale + cy + p.dy * H};
    };
    ComPtr<ID2D1BitmapBrush> b;
    if (FAILED(win_->CreateBitmapBrush(sheet, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), &b))) return;
    const auto o = to({0, 0, 0, 0});
    b->SetTransform(D2D1::Matrix3x2F(p.scale, 0, 0, p.scale, o.left, o.top));
    ComPtr<ID2D1BitmapBrush> where;  // the mask covers the window like the picture does
    if (FAILED(win_->CreateBitmapBrush(mask, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), &where))) return;
    const auto m = mask->GetSize();
    where->SetTransform(D2D1::Matrix3x2F((cover.right - cover.left) / m.width, 0, 0, (cover.bottom - cover.top) / m.height, cover.left, cover.top));
    const D2D1_RECT_F all = common(to(below), below), h = some(hole) ? to(hole) : D2D1_RECT_F{all.right, all.bottom, all.right, all.bottom};
    const float t = std::clamp(h.top, all.top, all.bottom), u = std::clamp(h.bottom, t, all.bottom);
    win_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    for (const D2D1_RECT_F r : {D2D1_RECT_F{all.left, all.top, all.right, t}, D2D1_RECT_F{all.left, t, std::min(h.left, all.right), u}, D2D1_RECT_F{std::max(h.right, all.left), t, all.right, u},
                                D2D1_RECT_F{all.left, u, all.right, all.bottom}}) {
      if (!some(r)) continue;
      ComPtr<ID2D1RectangleGeometry> g;
      if (SUCCEEDED(d2d()->CreateRectangleGeometry(r, &g))) win_->FillGeometry(g.Get(), b.Get(), where.Get());
    }
    win_->SetAntialiasMode(edges);
  };
  page(old.Get(), leaving_.Get(), themes::pose_at(how.leaving, v.at), !flies ? D2D1_RECT_F{} : way.back ? way.big : way.small);
  page(now.Get(), coming_.Get(), themes::pose_at(how.coming, v.at), !flies ? D2D1_RECT_F{} : way.back ? way.small : way.big);

  if (flies) {
    const float k = std::clamp((way.back ? 1 - v.at : v.at) * 1.03f, 0.f, 1.f), e = k * k * k * (k * (6 * k - 15) + 10);
    auto mix = [&](float a, float b) { return a + (b - a) * e; };
    const D2D1_RECT_F &s = way.small, &g = way.big, r{mix(s.left, g.left), mix(s.top, g.top), mix(s.right, g.right), mix(s.bottom, g.bottom)};
    auto one = [&](ID2D1Bitmap* sheet, D2D1_RECT_F from, bool bottom, float a) {  // that part of the page, filling r and never stretched
      ComPtr<ID2D1BitmapBrush> b;
      if (a <= 0 || !sheet || FAILED(win_->CreateBitmapBrush(sheet, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR), D2D1::BrushProperties(a), &b))) return;
      const float z = std::max((r.right - r.left) / (from.right - from.left), (r.bottom - r.top) / (from.bottom - from.top));
      const float y = bottom ? r.bottom - from.bottom * z : r.top - from.top * z;
      b->SetTransform(D2D1::Matrix3x2F(z, 0, 0, z, r.left - from.left * z, y));
      win_->FillRoundedRectangle({r, 16, 16}, b.Get());
    };
    ID2D1Bitmap *a = (way.back ? now : old).Get(), *b = (way.back ? old : now).Get();
    if (!small_melt_) small_melt_ = melt(a, s);
    if (!big_melt_) big_melt_ = melt(b, g);
    auto whole = [](ID2D1Bitmap* m) { const auto z = m ? m->GetSize() : D2D1_SIZE_F{1, 1}; return D2D1_RECT_F{0, 0, z.width, z.height}; };
    win_->PushAxisAlignedClip(below, D2D1_ANTIALIAS_MODE_ALIASED);
    // Its words melt, the soft one becomes the other, and the new words come out of that. The lowest one stays, so nothing shines through.
    if (k < 0.58f) {
      one(a, s, true, 1);
      one(small_melt_.Get(), whole(small_melt_.Get()), true, between(k, 0.24f, 0.46f));
      one(big_melt_.Get(), whole(big_melt_.Get()), false, between(k, 0.42f, 0.58f));
    } else {
      one(b, g, false, 1);
      one(big_melt_.Get(), whole(big_melt_.Get()), false, 1 - between(k, 0.58f, 0.80f));
    }
    win_->PopAxisAlignedClip();
  }

  // The header: as dark behind as on every page, also where the video has no page.
  const float open = 1 - themes::value_at(how.covered, v.at, 1);
  ComPtr<ID2D1SolidColorBrush> dark;
  if (open > 0.01f && SUCCEEDED(win_->CreateSolidColorBrush(rgb(palette().c.night, 0.5f * open), &dark))) win_->FillRectangle({0, 0, W, way.head}, dark.Get());
  const D2D1_RECT_F head{0, 0, W, way.head};
  win_->DrawBitmap(now.Get(), head, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, head);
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

ID2D1SolidColorBrush* Canvas::brush(UINT32 c, float a) { return ink(of_theme(c, Paint::Text), a); }

ID2D1SolidColorBrush* Canvas::ink(UINT32 c, float a) {
  if (!brush_) rt_->CreateSolidColorBrush(rgb(c, a), &brush_);
  brush_->SetColor(rgb(c, a));
  return brush_.Get();
}

void Canvas::clear(UINT32 c) { rt_->Clear(layered_ ? D2D1::ColorF(0, 0, 0, 0) : rgb(c)); }

void Canvas::fill(D2D1_RECT_F r, UINT32 c, float a, float radius) {
  const float s = layered_ && a > 0.94f && glass_ ? (a > 1 ? 1 : solid(c)) : 0;  // more than 1: nothing shines through, for Windows' own text boxes on it
  a = std::min(a, 1.f);
  if (s > 0) {  // instead of what was there, not on top of it: words underneath never shine through
    glass_->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
    plain_fill(r, ink(of_theme(c, Paint::Fill), s * a), radius);
    glass_->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    return;
  }
  plain_fill(r, ink(of_theme(c, Paint::Fill), a), radius);
}

void Canvas::plain_fill(D2D1_RECT_F r, ID2D1Brush* b, float radius) {
  if (radius > 0) rt_->FillRoundedRectangle({r, radius, radius}, b);
  else rt_->FillRectangle(r, b);
}

void Canvas::stroke(D2D1_RECT_F r, UINT32 c, float a, float radius, float width) {
  const float h = width / 2;
  D2D1_RECT_F in{r.left + h, r.top + h, r.right - h, r.bottom - h};
  if (radius > 0) rt_->DrawRoundedRectangle({in, radius, radius}, brush(c, a), width);
  else rt_->DrawRectangle(in, brush(c, a), width);
}

void Canvas::line(D2D1_POINT_2F p0, D2D1_POINT_2F p1, UINT32 c, float a, float width) {
  rt_->DrawLine(p0, p1, ink(of_theme(c, Paint::Line), a), width);
}

void Canvas::circle(D2D1_POINT_2F c, float r, UINT32 col, float a) { rt_->FillEllipse({c, r, r}, ink(of_theme(col, Paint::Dot), a)); }

void Canvas::fade(D2D1_RECT_F r, UINT32 c, float top_a, float bottom_a, float radius) {
  c = of_theme(c, Paint::Fill);
  D2D1_GRADIENT_STOP st[2] = {{0.f, rgb(c, top_a)}, {1.f, rgb(c, bottom_a)}};
  ComPtr<ID2D1GradientStopCollection> coll;
  rt_->CreateGradientStopCollection(st, 2, &coll);
  ComPtr<ID2D1LinearGradientBrush> br;
  rt_->CreateLinearGradientBrush({{0, r.top}, {0, r.bottom}}, coll.Get(), &br);
  if (radius > 0) {
    rt_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
    rt_->FillRoundedRectangle({{r.left, r.top - 2 * radius, r.right, r.bottom}, radius, radius}, br.Get());
    rt_->PopAxisAlignedClip();
  } else rt_->FillRectangle(r, br.Get());
}

void Canvas::hgrad(D2D1_RECT_F r, UINT32 a, UINT32 b, float alpha, float radius) {
  a = of_theme(a, Paint::Gradient), b = of_theme(b, Paint::Gradient);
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
