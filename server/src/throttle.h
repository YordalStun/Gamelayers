#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>

namespace gl::server {

// A shared speed limit. Every transfer in one direction asks here before it
// moves a block, so the limit holds however many friends are connected.
class Throttle {
 public:
  void set_mbps(double mbps) { rate_ = mbps > 0 ? mbps * 1e6 / 8 : 0; }  // 0 = no limit
  // How big a block to move at once: small when slow, so progress stays smooth.
  size_t block(size_t max) const {
    const double r = rate_;
    return r <= 0 ? max : std::clamp<size_t>(static_cast<size_t>(r / 8), size_t{4096}, max);
  }
  // Waits for this block's turn. Returns early when `stop` turns true.
  void take(size_t bytes, const std::atomic<bool>& run) {
    const double r = rate_;
    if (r <= 0) return;
    using clock = std::chrono::steady_clock;
    clock::time_point turn;
    {
      std::lock_guard lk(mu_);
      const auto now = clock::now();
      turn = std::max(now, next_);
      next_ = turn + std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(static_cast<double>(bytes) / r));
    }
    while (run && clock::now() < turn)
      std::this_thread::sleep_until(std::min(turn, clock::now() + std::chrono::milliseconds(200)));
  }

 private:
  std::atomic<double> rate_{0};
  std::mutex mu_;
  std::chrono::steady_clock::time_point next_{};
};

}  // namespace gl::server
