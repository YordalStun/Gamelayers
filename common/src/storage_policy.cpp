#include "gl/storage_policy.h"
#include <algorithm>

namespace gl {
CleanupPlan plan_cleanup(std::vector<StoredSession> sessions, uint64_t cap_bytes) {
  CleanupPlan p;
  for (auto& s : sessions) p.bytes_before += s.bytes;
  p.bytes_after = p.bytes_before;
  if (p.bytes_after <= cap_bytes) return p;
  std::sort(sessions.begin(), sessions.end(), [](auto& a, auto& b) { return a.age_days > b.age_days; });
  for (auto& s : sessions) {
    if (p.bytes_after <= cap_bytes) break;
    if (s.kept || s.recording) continue;
    p.remove.push_back(s.id);
    p.bytes_after -= s.bytes;
  }
  p.still_over_cap = p.bytes_after > cap_bytes;
  return p;
}

bool original_may_be_deleted(const StoredSession& s, double retention_days) {
  return s.archived && !s.kept && !s.recording && s.age_days > retention_days;
}
}  // namespace gl
