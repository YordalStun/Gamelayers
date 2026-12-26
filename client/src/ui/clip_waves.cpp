#include "ui/clip_waves.h"
#include <algorithm>
#include <cmath>
#include "../guard.h"
#include "../muxer.h"

namespace gl::ui {

std::vector<float> SoundWaves::at(const std::filesystem::path& file, int64_t from_ms, int64_t to_ms) {
  std::vector<float> out;
  if (file.empty() || to_ms <= 0) return out;
  from_ms = std::max<int64_t>(0, from_ms);
  const std::wstring name = file.wstring();
  std::lock_guard lk(mu_);
  for (int64_t t = from_ms / kStep * kStep; t < std::max(to_ms, from_ms + 1); t += kStep) {
    const Key k{name, t / kBlock};
    const auto it = have_.find(k);
    if (it == have_.end()) {
      if (std::find(wanted_.begin(), wanted_.end(), k) == wanted_.end()) wanted_.push_back(k);
      if (!worker_.joinable()) worker_ = std::thread([this] { guarded("sound waves", [this] { run(); return true; }); });
      more_.notify_one();
      continue;
    }
    if (!it->second) continue;
    const auto i = (size_t)((t - k.second * kBlock) / kStep);
    out.resize(std::max(out.size(), it->second->size()), 0.f);
    for (size_t s = 0; s < it->second->size(); ++s) if (i < (*it->second)[s].size()) out[s] = std::max(out[s], (*it->second)[s][i]);
  }
  return out;
}

void SoundWaves::let_go() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
    wanted_.clear();
  }
  more_.notify_one();
  if (worker_.joinable()) worker_.join();
  worker_ = {};
  stop_ = false;
}

void SoundWaves::run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  for (;;) {
    Key k;
    {
      std::unique_lock lk(mu_);
      more_.wait(lk, [&] { return stop_ || !wanted_.empty(); });
      if (stop_) return;
      k = wanted_.back();
    }
    auto got = std::make_shared<Tracks>(audio_envelopes(k.first, (k.second + 1) * kBlock, kStep, k.second * kBlock));
    for (auto& t : *got) for (auto& v : t) v = v <= -79 ? 0.f : (float)std::pow(10.0, v / 20.0);
    {
      std::lock_guard lk(mu_);
      if (have_.size() > 400) have_.clear();
      have_[k] = got->empty() ? nullptr : std::move(got);
      std::erase(wanted_, k);
    }
    if (hwnd_) PostMessageW(hwnd_, msg_, 0, 0);
  }
}

}  // namespace gl::ui
