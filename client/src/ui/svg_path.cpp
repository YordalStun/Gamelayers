#include "ui/svg_path.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include "ui/gfx.h"

namespace gl::ui {

namespace {
// A piece of an ellipse as curves of a quarter turn at most. (Direct2D has arcs of its own, but Wine doesn't
// draw them, and our test pictures come from there.)
void add_arc(ID2D1GeometrySink* out, D2D1_POINT_2F a, double rx, double ry, double turn, bool large, bool clockwise, D2D1_POINT_2F b) {
  rx = std::fabs(rx);
  ry = std::fabs(ry);
  if (rx < 1e-6 || ry < 1e-6) return out->AddLine(b);
  constexpr double pi = 3.14159265358979323846;
  const double c = std::cos(turn * pi / 180), s = std::sin(turn * pi / 180);
  const double dx = (a.x - b.x) / 2.0, dy = (a.y - b.y) / 2.0;
  const double px = c * dx + s * dy, py = -s * dx + c * dy;
  const double big = px * px / (rx * rx) + py * py / (ry * ry);
  if (big < 1e-12) return;
  if (big > 1) { rx *= std::sqrt(big); ry *= std::sqrt(big); }  // too small to reach: as large as it has to be
  const double q = rx * rx * py * py + ry * ry * px * px;
  double k = std::sqrt(std::max(0.0, (rx * rx * ry * ry - q) / q));
  if (large == clockwise) k = -k;
  const double cx = k * rx * py / ry, cy = -k * ry * px / rx;
  const double mx = c * cx - s * cy + (a.x + b.x) / 2.0, my = s * cx + c * cy + (a.y + b.y) / 2.0;
  const double t0 = std::atan2((py - cy) / ry, (px - cx) / rx), t1 = std::atan2((-py - cy) / ry, (-px - cx) / rx);
  double all = t1 - t0;
  if (clockwise && all < 0) all += 2 * pi;
  if (!clockwise && all > 0) all -= 2 * pi;
  const int n = std::max(1, (int)std::ceil(std::fabs(all) / (pi / 2) - 1e-6));
  const double step = all / n, h = 4.0 / 3 * std::tan(step / 4);
  auto at = [&](double u, double v) { return D2D1_POINT_2F{(float)(mx + c * u * rx - s * v * ry), (float)(my + s * u * rx + c * v * ry)}; };
  for (int i = 0; i < n; ++i) {
    const double u = t0 + step * i, v = u + step;
    D2D1_BEZIER_SEGMENT z;
    z.point1 = at(std::cos(u) - h * std::sin(u), std::sin(u) + h * std::cos(u));
    z.point2 = at(std::cos(v) + h * std::sin(v), std::sin(v) - h * std::cos(v));
    z.point3 = i + 1 == n ? b : at(std::cos(v), std::sin(v));
    out->AddBezier(z);
  }
}
}  // namespace

ComPtr<ID2D1PathGeometry> svg_path(const char* d) {
  ComPtr<ID2D1PathGeometry> g;
  ComPtr<ID2D1GeometrySink> out;
  if (FAILED(d2d()->CreatePathGeometry(&g)) || FAILED(g->Open(&out))) return {};
  const char* p = d;
  float x = 0, y = 0, x0 = 0, y0 = 0;
  char op = 0;
  bool open = false, bad = false;
  auto skip = [&] { while (*p == ' ' || *p == ',' || *p == '\n') ++p; };
  auto num = [&] {
    skip();
    // strtof would read "1.5.5" right, but "1-2" too: numbers may stand against each other.
    char* end = nullptr;
    const float v = std::strtof(p, &end);
    if (end == p) bad = true;
    else p = end;
    return v;
  };
  auto flag = [&] {  // the two switches of an arc may have nothing between them
    skip();
    if (*p != '0' && *p != '1') { bad = true; return false; }
    return *p++ == '1';
  };
  auto start = [&] {
    if (!open) out->BeginFigure({x, y}, D2D1_FIGURE_BEGIN_FILLED);
    open = true;
  };
  for (skip(); *p && !bad; skip()) {
    if (std::isalpha((unsigned char)*p)) op = *p++;
    else if (op == 'M') op = 'L';
    else if (op == 'm') op = 'l';
    const bool rel = std::islower((unsigned char)op);
    const float bx = rel ? x : 0, by = rel ? y : 0;
    switch (std::toupper((unsigned char)op)) {
      case 'M':
        if (open) out->EndFigure(D2D1_FIGURE_END_OPEN);
        open = false;
        x = bx + num();
        y = by + num();
        x0 = x;
        y0 = y;
        break;
      case 'L': start(); x = bx + num(); y = by + num(); out->AddLine({x, y}); break;
      case 'H': start(); x = bx + num(); out->AddLine({x, y}); break;
      case 'V': start(); y = by + num(); out->AddLine({x, y}); break;
      case 'C': {
        start();
        D2D1_BEZIER_SEGMENT s;
        s.point1.x = bx + num(); s.point1.y = by + num();
        s.point2.x = bx + num(); s.point2.y = by + num();
        x = bx + num(); y = by + num();
        s.point3 = {x, y};
        out->AddBezier(s);
        break;
      }
      case 'Q': {
        start();
        const float qx = bx + num(), qy = by + num(), fx = x, fy = y;
        x = bx + num(); y = by + num();
        out->AddBezier({{fx + (qx - fx) * 2 / 3, fy + (qy - fy) * 2 / 3}, {x + (qx - x) * 2 / 3, y + (qy - y) * 2 / 3}, {x, y}});
        break;
      }
      case 'A': {
        start();
        const float rx = num(), ry = num(), turn = num();
        const bool large = flag(), clockwise = flag();
        const float fx = x, fy = y;
        x = bx + num(); y = by + num();
        if (!bad) add_arc(out.Get(), {fx, fy}, rx, ry, turn, large, clockwise, {x, y});
        break;
      }
      case 'Z':
        if (open) out->EndFigure(D2D1_FIGURE_END_CLOSED);
        open = false;
        x = x0;
        y = y0;
        break;
      default: bad = true;
    }
  }
  if (open) out->EndFigure(D2D1_FIGURE_END_OPEN);
  if (FAILED(out->Close()) || bad) return {};
  return g;
}

}  // namespace gl::ui
