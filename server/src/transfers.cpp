#include "transfers.h"
#include <algorithm>
#include "gl/util.h"

namespace gl::server {

void Transfers::note(Dir dir, const std::string& id, const std::string& who, const std::string& what, int64_t n, int64_t done,
                     int64_t total) {
  std::lock_guard lk(mu_);
  const int64_t now = steady_ms();
  std::erase_if(t_, [&](auto& kv) { return !live(kv.second, now); });
  auto& t = t_[{dir, id, who}];
  if (!t.win_ms) t.win_ms = now;
  t.what = what;
  t.done = done;
  t.total = total;
  t.last_ms = now;
  t.win_bytes += n;
  if (const int64_t dt = now - t.win_ms; dt >= 1000) {
    const double r = static_cast<double>(t.win_bytes) * 1000.0 / static_cast<double>(dt);
    t.rate = t.rate > 0 ? t.rate * 0.4 + r * 0.6 : r;
    t.win_ms = now;
    t.win_bytes = 0;
  }
  (dir == In ? in_ : out_) += n;
}

void Transfers::finished(Dir dir, const std::string& id, const std::string& who) {
  std::lock_guard lk(mu_);
  t_.erase({dir, id, who});
}

bool Transfers::any(Dir dir) const {
  std::lock_guard lk(mu_);
  const int64_t now = steady_ms();
  return std::any_of(t_.begin(), t_.end(), [&](auto& kv) { return std::get<0>(kv.first) == dir && live(kv.second, now); });
}

bool Transfers::touching(const std::string& id) const {
  std::lock_guard lk(mu_);
  const int64_t now = steady_ms();
  return std::any_of(t_.begin(), t_.end(), [&](auto& kv) { return std::get<1>(kv.first) == id && live(kv.second, now); });
}

nlohmann::json Transfers::list() const {
  std::lock_guard lk(mu_);
  const int64_t now = steady_ms();
  auto out = nlohmann::json::array();
  for (auto& [k, t] : t_)
    if (live(t, now))
      out.push_back({{"who", std::get<2>(k)}, {"what", t.what}, {"sending", std::get<0>(k) == In}, {"done_bytes", t.done},
                     {"bytes", t.total}, {"bytes_per_s", static_cast<int64_t>(t.rate)}});
  return out;
}

std::pair<int64_t, int64_t> Transfers::rates() const {
  std::lock_guard lk(mu_);
  const int64_t now = steady_ms();
  double in = 0, out = 0;
  for (auto& [k, t] : t_)
    if (live(t, now)) (std::get<0>(k) == In ? in : out) += t.rate;
  return {static_cast<int64_t>(in), static_cast<int64_t>(out)};
}

std::pair<int64_t, int64_t> Transfers::take_totals() {
  std::lock_guard lk(mu_);
  return {std::exchange(in_, 0), std::exchange(out_, 0)};
}

}  // namespace gl::server
