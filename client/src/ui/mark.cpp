#include "ui/mark.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include "ui/gfx.h"
#include "ui/mark_name.h"
#include "ui/svg_path.h"

namespace gl::ui {
namespace {

constexpr UINT32 kShell = 0x3B3530, kRim = 0x8A8074, kTrap = 0x4A433C, kDark = 0x1B1714, kHub = 0xEFE3C6, kPack = 0x5B3826;
constexpr float kPi = 3.14159265f;

// Everything is painted by one of these. See-through goes over the whole drawing at once: its pieces lie on top of each other.
class Pen {
 public:
  Pen(ID2D1RenderTarget* rt, const D2D1::Matrix3x2F& place, float opacity) : rt_(rt) {
    rt->GetTransform(&old_);
    base_ = place * *D2D1::Matrix3x2F::ReinterpretBaseType(&old_);
    rt->SetTransform(base_);
    rt->CreateSolidColorBrush(rgb(0), &brush_);
    if (opacity < 0.999f && SUCCEEDED(rt->CreateLayer(&layer_)))
      rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::max(0.f, opacity)), layer_.Get());
    D2D1_STROKE_STYLE_PROPERTIES p{};
    p.startCap = p.endCap = D2D1_CAP_STYLE_ROUND;
    p.lineJoin = D2D1_LINE_JOIN_ROUND;
    d2d()->CreateStrokeStyle(p, nullptr, 0, &round_);
  }
  ~Pen() {
    if (layer_) rt_->PopLayer();
    rt_->SetTransform(old_);
  }
  void at(const D2D1::Matrix3x2F& m) { rt_->SetTransform(m * base_); }
  void rest() { rt_->SetTransform(base_); }

  void box(float x, float y, float w, float h, UINT32 c, float r = 0, float a = 1) {
    if (r > 0) rt_->FillRoundedRectangle({{x, y, x + w, y + h}, r, r}, ink(c, a));
    else rt_->FillRectangle({x, y, x + w, y + h}, ink(c, a));
  }
  void edge(float x, float y, float w, float h, UINT32 c, float r, float line) { rt_->DrawRoundedRectangle({{x, y, x + w, y + h}, r, r}, ink(c, 1), line); }
  void dot(float x, float y, float r, UINT32 c) { rt_->FillEllipse({{x, y}, r, r}, ink(c, 1)); }
  void line(float x, float y, float u, float v, UINT32 c, float w, float a = 1) { rt_->DrawLine({x, y}, {u, v}, ink(c, a), w, round_.Get()); }
  void fill(const char* d, UINT32 c, float a = 1) { if (auto g = shape(d)) rt_->FillGeometry(g, ink(c, a)); }
  void stroke(const char* d, UINT32 c, float w, float a = 1) { if (auto g = shape(d)) rt_->DrawGeometry(g, ink(c, a), w, round_.Get()); }
  void fill(const std::vector<D2D1_POINT_2F>& p, UINT32 c) {
    ComPtr<ID2D1PathGeometry> g;
    ComPtr<ID2D1GeometrySink> s;
    if (p.size() < 3 || FAILED(d2d()->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return;
    s->BeginFigure(p[0], D2D1_FIGURE_BEGIN_FILLED);
    s->AddLines(p.data() + 1, (UINT32)p.size() - 1);
    s->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (SUCCEEDED(s->Close())) rt_->FillGeometry(g.Get(), ink(c, 1));
  }
  void hub(float x, float y, float r, int teeth, float turn) {
    dot(x, y, r, kHub);
    dot(x, y, r * 0.66f, kDark);
    for (int i = 0; i < teeth; ++i) {
      at(D2D1::Matrix3x2F::Rotation(turn + 360.f * i / teeth) * D2D1::Matrix3x2F::Translation(x, y));
      box(-r * 0.13f, -r * 0.8f, r * 0.26f, r * 0.42f, kHub);
    }
    rest();
  }

 private:
  ID2D1SolidColorBrush* ink(UINT32 c, float a) {
    brush_->SetColor(rgb(c, a));
    return brush_.Get();
  }
  // Read once: the shapes never change. Drawing happens on one thread at a time in a window, but there are several windows.
  static ID2D1PathGeometry* shape(const char* d) {
    thread_local std::map<const char*, ComPtr<ID2D1PathGeometry>> all;
    auto it = all.find(d);
    if (it == all.end()) it = all.emplace(d, svg_path(d)).first;
    return it->second.Get();
  }
  ID2D1RenderTarget* rt_;
  D2D1_MATRIX_3X2_F old_{};
  D2D1::Matrix3x2F base_;
  ComPtr<ID2D1SolidColorBrush> brush_;
  ComPtr<ID2D1StrokeStyle> round_;
  ComPtr<ID2D1Layer> layer_;
};

// A circle of wound tape, as far as the window shows it. (No clipping: the tape can be on its way to the ground, turning.)
D2D1_POINT_2F in_window(float x, float y) {
  constexpr float l = -30, t = -8.8f, r = 30, b = 8.6f, q = 1.6f;
  x = std::clamp(x, l, r);
  y = std::clamp(y, t, b);
  const float cx = std::clamp(x, l + q, r - q), cy = std::clamp(y, t + q, b - q), dx = x - cx, dy = y - cy, d = std::hypot(dx, dy);
  if (d > q) { x = cx + dx * q / d; y = cy + dy * q / d; }
  return {x, y};
}

void wound_tape(Pen& p, float cx, float r) {
  std::vector<D2D1_POINT_2F> all;
  constexpr int n = 120;
  for (int i = 0; i < n; ++i) all.push_back(in_window(cx + r * std::cos(i * 2 * kPi / n), 0.1f + r * std::sin(i * 2 * kPi / n)));
  p.fill(all, kPack);
  for (float q : {7.6f, 9.3f, 11.f, 12.7f, 14.2f}) {
    if (q > r - 0.3f) break;
    for (int i = 0; i < n; ++i) {
      const float a = i * 2 * kPi / n, b = (i + 1) * 2 * kPi / n;
      const float x = cx + q * std::cos(a), y = 0.1f + q * std::sin(a), u = cx + q * std::cos(b), v = 0.1f + q * std::sin(b);
      if (std::min(y, v) > -8.7f && std::max(y, v) < 8.5f && std::min(x, u) > -29.9f && std::max(x, u) < 29.9f) p.line(x, y, u, v, 0x43281A, 0.25f);
    }
  }
}

void medium(Pen& p, float turn) {
  p.box(0.6f, 0.6f, 46.8f, 30.8f, kShell, 3.4f);
  p.edge(0.6f, 0.6f, 46.8f, 30.8f, kRim, 3.4f, 1.2f);
  p.fill("M13.5 24H34.5L36.8 30.6H11.2Z", kTrap);
  p.box(3.4f, 3.2f, 41.2f, 18.8f, kTapeCream, 1.8f);
  p.box(3.4f, 12.6f, 41.2f, 3, kTapeRed);
  p.box(3.4f, 15.6f, 41.2f, 2.9f, kTapeOrange);
  p.fill("M3.4 18.5H44.6V20.2A1.8 1.8 0 0 1 42.8 22H5.2A1.8 1.8 0 0 1 3.4 20.2Z", kTapeYellow);
  p.stroke("M9 6.6C12 5.2 13 8 16 6.8C19 5.6 20.5 5.4 23 6.8C25.5 8.2 28 7.6 30.5 6.4C33 5.2 36 7.4 39 6.2", kTapeInk, 1.5f);
  p.box(8.6f, 10, 30.8f, 8.9f, kDark, 4.45f);
  p.hub(14.2f, 14.45f, 3.3f, 3, turn);
  p.hub(33.8f, 14.45f, 3.3f, 3, turn);
}

void small(Pen& p) {
  p.box(0, 2, 16, 12, kRim, 1.6f);
  p.box(1, 3, 14, 10, kShell, 0.8f);
  p.box(2, 4, 12, 6, kTapeCream, 0.5f);
  p.box(2, 7, 12, 1, kTapeRed);
  p.box(2, 8, 12, 1, kTapeOrange);
  p.box(2, 9, 12, 1, kTapeYellow);
  p.box(3, 5, 10, 4, kDark, 2);
  p.box(4, 6, 2, 2, kHub, 0.6f);
  p.box(10, 6, 2, 2, kHub, 0.6f);
  p.box(5, 11, 6, 2, kRim, 0.3f);
}

void large(Pen& p, const Tape& t) {
  if (t.tangled) {
    constexpr const char* loose = "M-12 31C-16 43 -34 36 -30 47C-26 58 -6 52 -3 41C0 30 -18 38 -12 50C-6 62 14 55 17 43C20 31 4 37 6 48C8 59 30 53 33 42C36 31 24 38 27 31";
    p.stroke(loose, 0x6B4430, 2.3f);
    p.stroke(loose, 0x9A6A4D, 0.6f, 0.7f);
  }
  p.box(-49.6f, -31.6f, 99.2f, 63.2f, kShell, 4.2f);
  p.edge(-49.6f, -31.6f, 99.2f, 63.2f, kRim, 4.2f, 0.8f);
  p.line(-46, -31.1f, 46, -31.1f, 0xB5AA9B, 0.5f, 0.7f);
  p.fill("M-31 19.5H31L35 31.2H-35Z", kTrap);
  p.line(-31, 19.5f, 31, 19.5f, 0x756B60, 0.5f);
  for (float s : {-1.f, 1.f}) {
    p.dot(24 * s, 26.8f, 1.7f, kDark);
    p.dot(10 * s, 27.6f, 1.3f, kDark);
    for (float y : {-29.f, 28.8f}) {
      p.dot(47 * s, y, 1.15f, 0xA89D8E);
      p.line(47 * s - 0.7f, y, 47 * s + 0.7f, y, kDark, 0.3f);
      p.line(47 * s, y - 0.7f, 47 * s, y + 0.7f, kDark, 0.3f);
    }
  }
  p.box(-45, -28, 90, 42.5f, kTapeCream, 3);
  p.box(-45, -10.4f, 90, 0.8f, kTapeRed);
  p.box(-45, -6.6f, 90, 1, kTapeRed);
  p.box(-45, -3.4f, 90, 1.6f, kTapeRed);
  p.box(-45, 0.4f, 90, 2.4f, kTapeRed);
  p.box(-45, 4.4f, 90, 3.4f, kTapeOrange);
  p.fill("M-45 9.2H45V11.5A3 3 0 0 1 42 14.5H-42A3 3 0 0 1 -45 11.5Z", kTapeYellow);
  p.line(-40, -13, 40, -13, 0xB9AB8F, 0.3f);
  p.at(D2D1::Matrix3x2F::Scale(0.01f, 0.01f));
  p.fill(kMarkName, kTapeInk);
  p.rest();
  // What years in pockets and bags did to it.
  p.stroke("M45 -20L39 -22.4L36.5 -25L31 -28", 0xC9B993, 0.35f);
  p.stroke("M-45 8L-40.5 10.2L-37 14.5", 0xFFF3D6, 0.3f, 0.7f);
  p.stroke("M21 -28A16 16 0 0 0 45 -13.6", 0xB98A4E, 0.55f, 0.35f);
  p.fill("M-45.2 -12l.9 .5l-.2 1.6l.5 .9l-1.2 .8Z", kShell);
  p.fill("M45.2 5l-1 .7l.3 1.2l-.6 1l1.3 .9Z", kShell);
  p.fill("M-30 14.7l1.6 -.8l1.2 .3l1.4 -.4l.8 .9Z", kShell);
  p.fill("M28 -28.2l1.4 .7l1.8 -.3l1 -.4Z", kShell);
  p.fill("M-45.2 11.4l1.3 .4l.6 1.4l1.2 1.7l-3.1 0Z", kShell);
  // The window. What leaves one reel comes onto the other: the same amount of tape, so the same area.
  p.box(-30, -8.8f, 60, 17.4f, kDark, 1.6f);
  constexpr float full = 15.5f * 15.5f, empty = 7.4f * 7.4f;
  const float on = std::clamp(t.wound, 0.f, 1.f);
  wound_tape(p, -21, std::sqrt(full * (1 - on) + empty * on));
  wound_tape(p, 21, std::sqrt(full * on + empty * (1 - on)));
  p.fill("M-29 -8.8H-8L-19 8.6H-29Z", 0xFFFFFF, 0.05f);
  p.hub(-21, 0.1f, 5.6f, 6, t.turn);
  p.hub(21, 0.1f, 5.6f, 6, t.turn);
}

}  // namespace

void draw_tape(ID2D1RenderTarget* rt, const Tape& t, float opacity) {
  if (opacity <= 0) return;
  Pen p(rt, D2D1::Matrix3x2F::Identity(), opacity);
  large(p, t);
}

void draw_mark(ID2D1RenderTarget* rt, D2D1_RECT_F box, float opacity, float turn) {
  if (opacity <= 0) return;
  const float w = box.right - box.left, x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
  D2D1_MATRIX_3X2_F now;
  FLOAT dx = 96, dy = 96;
  rt->GetTransform(&now);
  rt->GetDpi(&dx, &dy);
  const float px = w * std::hypot(now._11, now._12) * dx / 96;
  const float units = px <= 24.5f ? 16.f : px < 90 ? 48.f : 100.f, s = w / units;
  const D2D1_POINT_2F mid = px <= 24.5f ? D2D1_POINT_2F{8, 8} : px < 90 ? D2D1_POINT_2F{24, 16} : D2D1_POINT_2F{0, 0};
  Pen p(rt, D2D1::Matrix3x2F::Translation(-mid.x, -mid.y) * D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(x, y), opacity);
  if (px <= 24.5f) small(p);
  else if (px < 90) medium(p, turn);
  else large(p, {0.3f, turn, false});
}

void draw_name(ID2D1RenderTarget* rt, float x, float top, float bottom, UINT32 color, float alpha) {
  constexpr float l = -3281, t = -2417, b = -1563;  // where the letters are in kMarkName
  const float s = (bottom - top) / (b - t);
  Pen p(rt, D2D1::Matrix3x2F::Translation(-l, -t) * D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(x, top), 1);
  p.fill(kMarkName, color, alpha);
}

void draw_play(ID2D1RenderTarget* rt, D2D1_RECT_F box, UINT32 color, float alpha) {
  const float s = (box.right - box.left) / 24;
  Pen p(rt, D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(box.left, box.top), alpha);
  p.fill("M7 4.6L19.4 12L7 19.4Z", color);
  p.stroke("M7 4.6L19.4 12L7 19.4Z", color, 2.4f);
}

}  // namespace gl::ui
