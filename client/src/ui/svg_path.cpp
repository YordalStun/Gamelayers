#include "ui/svg_path.h"
#include <cctype>
#include <cstdlib>
#include "ui/gfx.h"

namespace gl::ui {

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
      case 'A': {
        start();
        D2D1_ARC_SEGMENT s{};
        s.size.width = num(); s.size.height = num();
        s.rotationAngle = num();
        s.arcSize = flag() ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
        s.sweepDirection = flag() ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
        x = bx + num(); y = by + num();
        s.point = {x, y};
        out->AddArc(s);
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
