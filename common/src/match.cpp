#include "gl/match.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "gl/cs2.h"
#include "gl/pack_engine.h"
#include "gl/session.h"

namespace gl {

// Two PCs' clocks rarely differ by more than a few seconds, and two matches on
// the same map can't share the same round start within this window.
constexpr int64_t kSameMomentMs = 20'000;

static std::optional<std::pair<cs2::Anchor, cs2::Anchor>> both(const std::string& a, const std::string& b) {
  auto x = cs2::parse_anchor_key(a), y = cs2::parse_anchor_key(b);
  if (!x || !y) return std::nullopt;
  if (x->map != y->map || x->mode != y->mode || x->round != y->round) return std::nullopt;
  if (std::llabs(x->unix_ms - y->unix_ms) > kSameMomentMs) return std::nullopt;
  return std::make_pair(*x, *y);
}

bool same_match(const std::string& mine, const std::string& theirs) {
  if (mine.empty() || theirs.empty()) return false;
  if (mine.rfind("cs2|", 0) == 0 || theirs.rfind("cs2|", 0) == 0) return both(mine, theirs).has_value();
  if (const auto a = packs::parse_pack_key(mine), b = packs::parse_pack_key(theirs); a && b) return packs::same_pack_match(*a, *b);
  return mine == theirs;
}

std::optional<int64_t> shared_moment_offset(const std::string& mine, const std::string& theirs) {
  if (const auto a = packs::parse_pack_key(mine), b = packs::parse_pack_key(theirs); a && b) return packs::pack_offset(*a, *b);
  auto p = both(mine, theirs);
  if (!p) return std::nullopt;
  return p->first.rec_ms - p->second.rec_ms;
}

std::optional<int64_t> game_clock_zero(const std::vector<Marker>& markers) {
  std::vector<int64_t> zeros;
  for (auto& m : markers) {
    if (!m.detail.is_object()) continue;
    auto t = m.detail.find("game_time_s");
    if (t != m.detail.end() && t->is_number() && m.time_ms > 0) zeros.push_back(m.time_ms - std::llround(t->get<double>() * 1000));
  }
  if (zeros.empty()) return std::nullopt;
  std::nth_element(zeros.begin(), zeros.begin() + (ptrdiff_t)(zeros.size() / 2), zeros.end());
  return zeros[zeros.size() / 2];
}

float catch_up_rate(int64_t ahead_ms, float rate) {
  const int64_t d = std::llabs(ahead_ms);
  // A tenth of a second apart isn't seen between two views, and every new speed is a hiccup for the player.
  if (d < 25 || (rate == 1.f && d < 110)) return 1.f;
  // In steps of a twentieth, so the player isn't told a new speed ten times a second.
  const int64_t steps = std::clamp<int64_t>((d + 25) / 50, 1, ahead_ms > 0 ? 4 : 5);
  return 1.f + (float)(ahead_ms > 0 ? -steps : steps) * 0.05f;
}

}  // namespace gl
