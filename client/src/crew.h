#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "gl/util.h"

namespace gl {

// The friend-server side of the Library's Crew page and multi-cam view.
// Every call blocks: run them off the UI thread.

struct CrewMember {
  std::string name, role, state, game_id;  // state: in_game | queue | idle | offline
  bool build_ok = true;
};
struct CrewVideo {
  std::string id, owner, session_id, game_id, match_key, start_utc, kind;  // kind: multicam | full
  int64_t duration_ms = 0, bytes = 0, range_start_ms = 0, range_end_ms = 0;
};
struct CrewRequest {
  int64_t id = 0;
  std::string requester, owner, session_id, match_key, status, upload_id, created_utc;
  int64_t range_start_ms = 0, range_end_ms = 0, est_bytes = 0;
  bool for_me = false;
};
struct CrewData {
  bool ok = false;
  std::string error;           // why not, in plain words
  bool configured = false;     // has a setup file at all
  std::string group, me;
  int64_t cap_bytes = 0, used_bytes = 0;
  std::string week_resets_utc;
  std::vector<CrewMember> members;
  std::vector<CrewVideo> videos;
  std::vector<CrewRequest> requests;
};

CrewData fetch_crew();
fs::path crew_cache_file(const std::string& upload_id);  // where a friend's video is kept
bool download_crew_video(const CrewVideo& v, const std::function<bool()>& cancel,
                         const std::function<void(double)>& progress, std::string* err);
// Ask a friend for full quality of [start, end) of their recording of a match.
bool request_full_quality(const CrewVideo& from, int64_t start_ms, int64_t end_ms, std::string* err);
// The owner's answer. Approving cuts the range from the local recording (all
// audio tracks), uploads it and approves it; declining just says no.
bool answer_full_quality(const CrewRequest& r, bool approve, const fs::path& recordings_root,
                         const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                         std::string* err);

}  // namespace gl
