#include "gl/look_change.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <thread>

namespace gl::look {
namespace {

float step(float a, float b, float x) {
  const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
  return t * t * (3 - 2 * t);
}
float lum(const float* c) { return c[0] * 0.30f + c[1] * 0.59f + c[2] * 0.11f; }  // red, green, blue

// Rows next to each other, on a few threads.
void rows(int h, const std::function<void(int, int)>& f) {
  const int n = std::clamp((int)std::thread::hardware_concurrency() - 1, 1, 4);
  if (n == 1 || h < 32) return f(0, h);
  std::vector<std::thread> t;
  for (int i = 1; i < n; ++i) t.emplace_back([&, i] { f(h * i / n, h * (i + 1) / n); });
  f(0, h / n);
  for (auto& x : t) x.join();
}

float hash(int x, int y) {
  uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
  n = (n ^ (n >> 13)) * 1274126177u;
  return (float)((n ^ (n >> 16)) & 0xFFFF) / 65535.f;
}
float cloud(float x, float y) {
  const int i = (int)std::floor(x), j = (int)std::floor(y);
  float u = x - i, v = y - j;
  u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
  return (hash(i, j) * (1 - u) + hash(i + 1, j) * u) * (1 - v) + (hash(i, j + 1) * (1 - u) + hash(i + 1, j + 1) * u) * v;
}

}  // namespace

float eased(double seconds, double takes) {
  const double x = std::clamp(seconds / std::max(0.01, takes), 0.0, 1.0);
  return (float)(x * x * (3 - 2 * x));
}

Light study(const Picture& p) {
  constexpr int W = 48, H = 27;
  Light l;
  if (p.empty()) return l;
  std::array<std::array<float, 3>, W * H> c{};
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const int x0 = p.w * x / W, x1 = std::max(x0 + 1, p.w * (x + 1) / W), y0 = p.h * y / H, y1 = std::max(y0 + 1, p.h * (y + 1) / H);
      const int sx = std::max(1, (x1 - x0) / 6), sy = std::max(1, (y1 - y0) / 6);
      float s[3] = {}, n = 0;
      for (int j = y0; j < std::min(y1, p.h); j += sy)
        for (int i = x0; i < std::min(x1, p.w); i += sx) {
          const uint8_t* q = &p.px[((size_t)j * p.w + i) * 4];
          s[0] += q[2], s[1] += q[1], s[2] += q[0], n += 1;
        }
      for (int k = 0; k < 3; ++k) c[y * W + x][k] = n > 0 ? s[k] / n / 255 : 0;
    }
  std::vector<float> v(W * H);
  for (int i = 0; i < W * H; ++i) v[i] = lum(c[i].data());
  auto sorted = v;
  std::sort(sorted.begin(), sorted.end());
  auto at = [&](double f) { return sorted[(size_t)(f * (sorted.size() - 1))]; };
  const float from = at(0.72), top = at(0.985), bright = at(0.86);
  float sx = 0, sy = 0, sw = 0, r[3] = {};
  for (int i = 0; i < W * H; ++i) {
    const float e = std::pow(std::max(0.f, v[i] - bright), 1.2f);
    sw += e, sx += e * (i % W), sy += e * (i / W);
    for (int k = 0; k < 3; ++k) r[k] += c[i][k] * e;
  }
  if (sw > 0) l.x = (sx / sw + 0.5f) / W, l.y = std::max(-0.25f, (sy / sw + 0.5f) / H - 0.34f);
  l.from = from;
  l.range = std::max(0.06f, top - from);
  l.gain = std::clamp((top - 0.1f) * 2.2f, 0.f, 1.f);
  const float m = std::max({r[0], r[1], r[2], 1e-6f});
  for (int k = 0; k < 3; ++k) l.tint[k] = 0.35f + 0.65f * r[k] / m;
  return l;
}

namespace {

using SoftV = std::vector<float>;

// Half, quarter, eighth of the size..., each a little blurred: any softness lies between two of them.
template <class S> void soften(const Picture& p, std::vector<S>* out, int levels) {
  out->resize(levels);
  for (int l = 0; l < levels; ++l) {
    S& d = (*out)[l];
    const int pw = l ? (*out)[l - 1].w : p.w, ph = l ? (*out)[l - 1].h : p.h;
    d.w = std::max(1, pw / 2), d.h = std::max(1, ph / 2);
    d.c.resize((size_t)d.w * d.h * 3);
    const float* s = l ? (*out)[l - 1].c.data() : nullptr;
    rows(d.h, [&, l](int y0, int y1) {
      for (int y = y0; y < y1; ++y)
        for (int x = 0; x < d.w; ++x) {
          float* o = &d.c[((size_t)y * d.w + x) * 3];
          const int xa = std::min(x * 2, pw - 1), xb = std::min(x * 2 + 1, pw - 1), ya = std::min(y * 2, ph - 1), yb = std::min(y * 2 + 1, ph - 1);
          if (l) {
            for (int k = 0; k < 3; ++k)
              o[k] = (s[((size_t)ya * pw + xa) * 3 + k] + s[((size_t)ya * pw + xb) * 3 + k] + s[((size_t)yb * pw + xa) * 3 + k] + s[((size_t)yb * pw + xb) * 3 + k]) * 0.25f;
          } else {
            const uint8_t* q = p.px.data();
            for (int k = 0; k < 3; ++k)
              o[k] = (q[((size_t)ya * pw + xa) * 4 + 2 - k] + q[((size_t)ya * pw + xb) * 4 + 2 - k] + q[((size_t)yb * pw + xa) * 4 + 2 - k] + q[((size_t)yb * pw + xb) * 4 + 2 - k]) / 1020.f;
          }
        }
    });
  }
  for (int l = 1; l < levels; ++l) {  // the small ones: no edges between their points when they're spread out
    S& d = (*out)[l];
    SoftV t = d.c;
    for (int y = 0; y < d.h; ++y)
      for (int x = 0; x < d.w; ++x)
        for (int k = 0; k < 3; ++k) {
          const int l_ = std::max(0, x - 1), r_ = std::min(d.w - 1, x + 1);
          t[((size_t)y * d.w + x) * 3 + k] = (d.c[((size_t)y * d.w + l_) * 3 + k] + 2 * d.c[((size_t)y * d.w + x) * 3 + k] + d.c[((size_t)y * d.w + r_) * 3 + k]) * 0.25f;
        }
    for (int y = 0; y < d.h; ++y)
      for (int x = 0; x < d.w; ++x)
        for (int k = 0; k < 3; ++k) {
          const int u = std::max(0, y - 1), v = std::min(d.h - 1, y + 1);
          d.c[((size_t)y * d.w + x) * 3 + k] = (t[((size_t)u * d.w + x) * 3 + k] + 2 * t[((size_t)y * d.w + x) * 3 + k] + t[((size_t)v * d.w + x) * 3 + k]) * 0.25f;
        }
  }
}

template <class S> void pick(const S& s, float u, float v, float* o) {  // between four points
  const float x = std::clamp(u * s.w - 0.5f, 0.f, (float)s.w - 1), y = std::clamp(v * s.h - 0.5f, 0.f, (float)s.h - 1);
  const int i = (int)x, j = (int)y, i1 = std::min(i + 1, s.w - 1), j1 = std::min(j + 1, s.h - 1);
  const float a = x - i, b = y - j;
  const float *p = &s.c[((size_t)j * s.w + i) * 3], *q = &s.c[((size_t)j * s.w + i1) * 3], *r = &s.c[((size_t)j1 * s.w + i) * 3], *t = &s.c[((size_t)j1 * s.w + i1) * 3];
  for (int k = 0; k < 3; ++k) o[k] = (p[k] * (1 - a) + q[k] * a) * (1 - b) + (r[k] * (1 - a) + t[k] * a) * b;
}

// One row of a small picture, spread over w points.
struct Spread {
  std::vector<int> at;
  std::vector<float> part, line;
  void set(int from, int w) {
    if ((int)at.size() == w && w_ == from) return;
    w_ = from;
    at.resize(w), part.resize(w), line.resize((size_t)from * 3);
    for (int x = 0; x < w; ++x) {
      const float u = std::clamp((x + 0.5f) * from / w - 0.5f, 0.f, (float)from - 1);
      at[x] = std::min((int)u, std::max(0, from - 2));
      part[x] = from > 1 ? u - at[x] : 0;
    }
  }
  template <class S> void row(const S& s, int y, int h, int w, float* o, float k, bool add) {
    set(s.w, w);
    const float v = std::clamp((y + 0.5f) * s.h / h - 0.5f, 0.f, (float)s.h - 1);
    const int j = (int)v, j1 = std::min(j + 1, s.h - 1);
    const float b = v - j, *p = &s.c[(size_t)j * s.w * 3], *q = &s.c[(size_t)j1 * s.w * 3];
    for (int i = 0; i < s.w * 3; ++i) line[i] = (p[i] * (1 - b) + q[i] * b) * k;
    const int next = s.w > 1 ? 3 : 0;
    for (int x = 0; x < w; ++x) {
      const float *l = &line[(size_t)at[x] * 3], a = part[x];
      for (int c = 0; c < 3; ++c) {
        const float z = l[c] * (1 - a) + l[c + next] * a;
        o[x * 3 + c] = add ? o[x * 3 + c] + z : z;
      }
    }
  }
  int w_ = 0;
};

// A picture as soft as `level` says (0: as it is, 1: half the size's detail, ...), row by row.
template <class S> void soft_row(const Picture& p, const std::vector<S>& s, float level, int y, Spread& a, Spread& b, float* o) {
  if (level < 1) {
    const uint8_t* q = &p.px[(size_t)y * p.w * 4];
    const float k = (1 - level) / 255.f;
    for (int x = 0; x < p.w; ++x) o[x * 3] = q[x * 4 + 2] * k, o[x * 3 + 1] = q[x * 4 + 1] * k, o[x * 3 + 2] = q[x * 4] * k;
    if (level > 0.001f) b.row(s[0], y, p.h, p.w, o, level, true);
    return;
  }
  const int n = std::min((int)level, (int)s.size() - 1);
  const float f = std::min(1.f, level - n);
  a.row(s[n - 1], y, p.h, p.w, o, 1 - f, false);
  if (f > 0.001f) b.row(s[n], y, p.h, p.w, o, f, true);
}

}  // namespace

void Change::frame(const Picture& a, const Light& la, const Picture& b, const Light& lb, float p, Picture* out) {
  if (a.empty() || b.empty() || a.w != b.w || a.h != b.h || p >= 1) {
    *out = b;
    return;
  }
  const int W = b.w, H = b.h;
  out->w = W, out->h = H;
  out->px.resize((size_t)W * H * 4);
  constexpr int kLevels = 6;
  soften(a, &of_a_, kLevels);
  soften(b, &of_b_, kLevels);
  const float aspect = (float)W / H;
  float at[2] = {la.x + (lb.x - la.x) * p, la.y + (lb.y - la.y) * p}, tint[3];
  for (int k = 0; k < 3; ++k) tint[k] = (la.tint[k] + (lb.tint[k] - la.tint[k]) * p) * beams_;

  // Where the light is, in both pictures.
  const float q = step(0.1f, 0.8f, p);
  rays_.w = tmp_.w = 320, rays_.h = tmp_.h = 180;
  rays_.c.resize(320 * 180 * 3), tmp_.c.resize(320 * 180 * 3);
  if (beams_ > 0) {
    rows(180, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y)
        for (int x = 0; x < 320; ++x) {
          float s[3], t[3], *o = &tmp_.c[((size_t)y * 320 + x) * 3];
          pick(of_a_[1], (x + 0.5f) / 320, (y + 0.5f) / 180, s);
          pick(of_b_[1], (x + 0.5f) / 320, (y + 0.5f) / 180, t);
          const float ka = step(la.from, la.from + la.range, lum(s)) * la.gain * (1 - q), kb = step(lb.from, lb.from + lb.range, lum(t)) * lb.gain * q;
          for (int k = 0; k < 3; ++k) o[k] = s[k] * ka + t[k] * kb;
        }
    });
    // Stretched into beams, away from where it comes from: first fine, then far.
    auto streak = [&](const Soft& from, Soft& to, float reach) {
      rows(180, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y)
          for (int x = 0; x < 320; ++x) {
            const float u = (x + 0.5f) / 320, v = (y + 0.5f) / 180, du = (at[0] - u) * reach, dv = (at[1] - v) * reach;
            float s[3] = {}, c[3], w = 0, k = 1;
            for (int i = 0; i < 18; ++i, k *= 0.94f) {
              pick(from, u + du * i, v + dv * i, c);
              for (int n = 0; n < 3; ++n) s[n] += c[n] * k;
              w += k;
            }
            float* o = &to.c[((size_t)y * 320 + x) * 3];
            for (int n = 0; n < 3; ++n) o[n] = s[n] / w;
          }
      });
    };
    streak(tmp_, rays_, 0.0026f);
    streak(rays_, tmp_, 0.042f);
    const float g = std::pow(std::sin(3.14159f * p), 1.3f) * 2.7f;
    for (size_t i = 0; i < tmp_.c.size(); ++i) rays_.c[i] = 1 - (1 - std::exp(-tmp_.c[i] * tint[i % 3] * g)) * 0.86f;  // how much of the dark stays
  } else {
    std::fill(rays_.c.begin(), rays_.c.end(), 1.f);
  }

  // Which parts of the new picture are there already: the bright ones come first, then outwards from the light.
  mask_.w = 160, mask_.h = 90;
  mask_.c.resize(160 * 90 * 3);
  const float full = std::max(lb.from + lb.range, 0.05f);
  for (int y = 0; y < 90; ++y)
    for (int x = 0; x < 160; ++x) {
      const float u = (x + 0.5f) / 160, v = (y + 0.5f) / 90;
      float c[3];
      pick(of_b_[4], u, v, c);
      const float near = std::clamp(lum(c) / full, 0.f, 1.f), dx = (u - at[0]) * aspect, dy = v - at[1], d = std::clamp(std::sqrt(dx * dx + dy * dy) / 1.7f, 0.f, 1.f);
      const float when = 0.46f * (1 - near) + 0.36f * d + 0.18f * cloud(u * aspect * 3 + 7, v * 3 + 7);
      const float m = step(0, 1, (p * 1.55f - when) / 0.55f);
      float* o = &mask_.c[((size_t)y * 160 + x) * 3];
      o[0] = o[1] = o[2] = m;
    }

  const float go = step(0, 0.75f, p), come = 1 - step(0.3f, 1, p), sa = 4.2f * go * go, sb = 4.6f * come * come;
  rows(H, [&](int y0, int y1) {
    Spread s1, s2, s3, s4, s5, s6;
    std::vector<float> ra((size_t)W * 3), rb((size_t)W * 3), rm((size_t)W * 3), rr((size_t)W * 3);
    for (int y = y0; y < y1; ++y) {
      soft_row(a, of_a_, sa, y, s1, s2, ra.data());
      soft_row(b, of_b_, sb, y, s3, s4, rb.data());
      s5.row(mask_, y, H, W, rm.data(), 1, false);
      s6.row(rays_, y, H, W, rr.data(), 1, false);
      uint8_t* o = &out->px[(size_t)y * W * 4];
      for (int x = 0; x < W; ++x) {
        const float n = hash(x, y);  // a breath of grain, or the soft light shows steps
        for (int k = 0; k < 3; ++k) {
          const size_t i = (size_t)x * 3 + k;
          const float c = 1 - (1 - (ra[i] + (rb[i] - ra[i]) * rm[i])) * rr[i];
          o[x * 4 + 2 - k] = (uint8_t)std::clamp(c * 255.f + n, 0.f, 255.f);
        }
        o[x * 4 + 3] = 255;
      }
    }
  });
}

}  // namespace gl::look
