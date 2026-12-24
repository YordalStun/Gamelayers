#pragma once
#include <algorithm>
#include <cmath>

namespace gl {

// Keeps a sum of tracks under full scale. Sound that fits passes through untouched;
// a peak turns the volume down at once and it comes back over about a fifth of a second.
class Limiter {
 public:
  explicit Limiter(int rate = 48000) : back_(1.f - std::exp(-1.f / (0.07f * (float)rate))) {}
  void run(float& l, float& r) {
    const float peak = std::max(std::fabs(l), std::fabs(r));
    const float want = peak > kTop ? kTop / peak : 1.f;
    if (want < gain_) gain_ = want;
    else if (gain_ < 1.f) gain_ = std::min(want, gain_ + (1.f - gain_) * back_ + 1e-7f);
    l *= gain_;
    r *= gain_;
  }

 private:
  static constexpr float kTop = 0.98f;
  float back_, gain_ = 1.f;
};

}  // namespace gl
