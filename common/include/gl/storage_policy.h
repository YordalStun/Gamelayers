#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gl {

struct StoredSession {
  std::string id;
  uint64_t bytes = 0;
  double age_days = 0;
  bool kept = false;        // user pressed Keep: never removed automatically
  bool recording = false;   // in progress: never touched
  bool archived = false;    // has a verified archive copy
};

struct CleanupPlan {
  std::vector<std::string> remove;  // oldest first
  uint64_t bytes_before = 0;
  uint64_t bytes_after = 0;
  bool still_over_cap = false;      // only kept or in-progress footage left: pause recording and warn
};

// When total size passes the cap, remove the oldest eligible sessions first.
CleanupPlan plan_cleanup(std::vector<StoredSession> sessions, uint64_t cap_bytes);

// With an archive folder there are two places. When the recordings pass their limit the oldest ones
// move to the archive; only when there's no room there either does something go, the oldest first.
struct SpaceRules {
  uint64_t main_cap = 0;
  uint64_t archive_cap = 0;    // 0: one limit, main_cap, for both folders together
  uint64_t archive_free = 0;   // what the archive's drive can still take (UINT64_MAX: same drive, moving costs nothing)
};
struct SpaceStep {
  enum class Do { Move, RemoveMain, RemoveArchived } what = Do::Move;
  std::string id;
  bool operator==(const SpaceStep&) const = default;
};
// To be done in this order: room in the archive is made before something moves into it.
std::vector<SpaceStep> plan_space(const std::vector<StoredSession>& main, const std::vector<StoredSession>& archive, const SpaceRules& r);

// Originals may be deleted only after the archive is verified AND they are older than retention.
bool original_may_be_deleted(const StoredSession& s, double retention_days);

}  // namespace gl
