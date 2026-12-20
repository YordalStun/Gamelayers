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

// Originals may be deleted only after the archive is verified AND they are older than retention.
bool original_may_be_deleted(const StoredSession& s, double retention_days);

}  // namespace gl
