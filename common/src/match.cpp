#include "gl/match.h"
#include <cstdlib>
#include "gl/cs2.h"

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
  return mine == theirs;
}

std::optional<int64_t> shared_moment_offset(const std::string& mine, const std::string& theirs) {
  auto p = both(mine, theirs);
  if (!p) return std::nullopt;
  return p->first.rec_ms - p->second.rec_ms;
}

}  // namespace gl
