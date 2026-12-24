#pragma once
#include <algorithm>
#include <functional>
#include <mutex>
#include <vector>
#include "gl/limiter.h"

namespace gl {

// Adds several tracks up while they're being recorded. Every track hands in all of its samples
// from the start of the recording, silence included, so they line up by counting.
class LiveMix {
 public:
  // Stereo samples of the mix, in order; `pos` counts from the start.
  using Sink = std::function<void(const float* interleaved, int64_t frames, int64_t pos)>;
  LiveMix(int inputs, Sink sink) : at_((size_t)inputs, 0), sink_(std::move(sink)) {}

  void add(int input, const float* d, int64_t frames) {  // d = nullptr: silence
    std::lock_guard lk(mu_);
    int64_t& at = at_[(size_t)input];
    if (at < base_) {  // it was so late that the mix went on without it
      const int64_t skip = std::min(frames, base_ - at);
      at += skip;
      frames -= skip;
      if (d) d += skip * 2;
    }
    if (frames <= 0) return;
    const size_t from = (size_t)(at - base_) * 2, n = (size_t)frames * 2;
    if (sum_.size() < from + n) sum_.resize(from + n, 0.f);
    if (d) for (size_t i = 0; i < n; ++i) sum_[from + i] += d[i];
    at += frames;
    give(std::max(*std::min_element(at_.begin(), at_.end()), *std::max_element(at_.begin(), at_.end()) - kLate));
  }

  void finish() {
    std::lock_guard lk(mu_);
    give(*std::max_element(at_.begin(), at_.end()));
  }

 private:
  static constexpr int64_t kLate = 48000 * 5;  // a track that stops altogether holds the others up this long at most
  void give(int64_t until) {
    const int64_t n = until - base_;
    if (n <= 0) return;
    for (int64_t i = 0; i < n; ++i) limit_.run(sum_[(size_t)i * 2], sum_[(size_t)i * 2 + 1]);
    sink_(sum_.data(), n, base_);
    sum_.erase(sum_.begin(), sum_.begin() + (ptrdiff_t)n * 2);
    base_ = until;
  }

  std::mutex mu_;
  std::vector<int64_t> at_;  // how far each track is
  std::vector<float> sum_;   // from base_ on
  int64_t base_ = 0;
  Limiter limit_;
  Sink sink_;
};

}  // namespace gl
