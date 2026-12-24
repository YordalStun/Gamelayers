#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/session.h"
#include "gl/util.h"
#include "matches.h"

namespace gl {

// The friend-server side of the Crew pages and multi-cam view.
// Every call blocks: run them off the UI thread.

struct CrewMember {
  std::string username;           // who they are to the server
  std::string name;               // what the crew sees
  std::string role, state;        // state: in_game | queue | idle | offline
  std::string game_id, game;
  std::string since_utc;          // in this state since
  std::string last_seen_utc;
  bool build_ok = true;
  bool lan = false;               // their PC is on the server's network, in LAN Mode
};
struct CrewVideo {
  std::string id, owner, owner_name, session_id, game_id, game, match_key, start_utc;
  std::string kind;               // multicam | full | clip | game: a whole original recording, from LAN Mode
  bool lan = false;               // recorded in LAN Mode: stays on the server until its owner deletes it
  std::string title;              // clips
  int64_t duration_ms = 0, bytes = 0, range_start_ms = 0, range_end_ms = 0;
  std::vector<std::string> tracks;  // what its sound tracks are called, in order
  std::string shared_utc, until_utc;
};
struct CrewRequest {
  int64_t id = 0;
  std::string kind;               // range: a stretch of a game | any: described in words
  std::string requester, requester_name, owner, owner_name;
  std::string session_id, game_id, game, match_key, start_utc, note;
  std::string status;             // pending | uploading | awaiting_owner | approved | declined | cancelled | unavailable | expired
  std::string upload_id, created_utc;
  int64_t range_start_ms = 0, range_end_ms = 0, est_bytes = 0, sent_bytes = 0, bytes = 0;
  bool for_me = false, mine = false;
  bool owner_ok = false;          // the owner said yes; it goes out as soon as it's uploaded
  bool open() const { return status == "pending" || status == "uploading" || status == "awaiting_owner"; }
  bool needs_me() const { return for_me && open() && !owner_ok; }
};
// Someone's match as they played it: for the crew panel next to a video.
struct CrewPlayed {
  std::string owner, owner_name, session_id, game_id, game, match_key;
  int64_t start_ms = 0, duration_ms = 0;
  std::optional<int64_t> zero_ms;  // where the game's clock is at zero on their recording
  nlohmann::json score;            // like Session.extra.stats
  struct Moment { int64_t t = 0; std::string label, weight, source, kind; };  // kind: from a game pack, "kill", "goal"
  std::vector<Moment> moments;
};
std::vector<CrewPlayed> read_played(const nlohmann::json& body);
struct CrewPc { bool this_pc = false; std::string added_utc, expires_utc; };
struct CrewData {
  bool ok = false;
  bool configured = false;        // this PC has joined a crew
  bool signed_in = false;
  bool must_change_password = false;
  std::string error;              // why not ok, in plain words
  std::string group, me, name;    // crew, your user name, the name the crew sees
  bool is_admin = false;
  std::string invite;             // the crew's one-line invite (owner only)
  int64_t cap_bytes = 0, used_bytes = 0;
  int retention_days = 7;
  std::vector<CrewPc> pcs;
  std::vector<CrewMember> members;
  std::vector<CrewVideo> videos;
  std::vector<CrewRequest> requests;
  const CrewVideo* video(const std::string& id) const;
  std::string name_of(const std::string& username) const;
};

CrewData fetch_crew();
fs::path crew_cache_file(const std::string& upload_id);  // where a friend's video is kept
bool crew_cached(const CrewVideo& v);                    // it's here, whole
bool download_crew_video(const CrewVideo& v, const std::function<bool()>& cancel,
                         const std::function<void(uint64_t, uint64_t)>& progress, std::string* err);

// Asking for clips.
struct ClipAsk {
  std::string owner, note;                      // "any": just a note
  std::string session_id, game_id, game, match_key, start_utc;  // "range"
  int64_t range_start_ms = 0, range_end_ms = 0;
};
bool ask_for_clip(const ClipAsk& a, std::string* err);

// Something of yours on its way to the crew: a clip you chose to share, or the
// answer to a request. Kept on disk until it has arrived, so closing the app or
// starting a game only pauses it.
struct OutboxItem {
  std::string key;                // stable id for the transfer list
  std::string file;               // the clip (full path)
  std::string title, session_id, game_id, game, match_key, start_utc;
  int64_t duration_ms = 0, range_start_ms = 0, range_end_ms = 0;
  int64_t request_id = 0;         // 0 = shared without being asked
  std::string upload_id;          // once the server knows about it
};
std::vector<OutboxItem> load_outbox();
void add_to_outbox(OutboxItem item);  // or replaces the one with the same key
void drop_from_outbox(const std::string& key);

// Clips saved on this PC, newest first, to share or answer with.
struct LocalClip {
  fs::path file;
  std::string title, session_id, game_id, game, match_key, start_utc;
  int64_t start_ms = 0, end_ms = 0, bytes = 0;
};
std::optional<LocalClip> local_clip(const fs::path& dir, const Session& s, const nlohmann::json& clip);  // nothing if its file is gone
OutboxItem to_outbox(const LocalClip& c, int64_t request_id = 0);
std::vector<LocalClip> local_clips(const MatchFolders& folders, size_t limit = 200);
std::optional<std::pair<fs::path, Session>> find_session(const MatchFolders& folders, const std::string& id);

// Safe reading of replies: a missing or odd value is 0 or "".
int64_t jint(const nlohmann::json& j, const char* k);
double jnum(const nlohmann::json& j, const char* k);
std::string jstr(const nlohmann::json& j, const char* k);
bool jbool(const nlohmann::json& j, const char* k, bool fallback = false);
const nlohmann::json& jlist(const nlohmann::json& j, const char* k);  // an array, maybe empty
const nlohmann::json& jobj(const nlohmann::json& j, const char* k);   // an object, maybe empty

}  // namespace gl
