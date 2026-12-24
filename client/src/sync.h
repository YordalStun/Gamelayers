#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "gl/session.h"
#include "gl/util.h"
#include "matches.h"

namespace gl {

class ServerApi;
class TransferBoard;

constexpr UINT WM_SYNC_SIGNIN = WM_APP + 20;  // the worker needs the user to sign in
constexpr UINT WM_SYNC_STATUS = WM_APP + 21;  // status text changed
constexpr UINT WM_SYNC_CREW = WM_APP + 22;    // something changed in the crew: fetch it again

// Background work for the Crew Clips server, on three threads:
//   heart  tells the crew you're here, every 30 s and at once when you start or leave a game,
//          and finds the server on this network when it's in LAN Mode
//   straight  what doesn't wait until you stop playing: who played what, with score and moments,
//          and in LAN Mode the original recordings
//   work   whenever you're not in a game: clips you said yes to, clips you shared, and the
//          720p multi-cam copy of each finished session. Uploads resume where they stopped.
class SyncWorker {
 public:
  ~SyncWorker() { stop(); }
  void start(HWND notify, MatchFolders folders, TransferBoard* board);
  void stop();        // says goodbye to the crew, then ends both threads
  void wake();
  // state: idle | queue | in_game
  void set_presence(const std::string& state, const std::string& game_id, const std::string& game_name, const std::string& match_key);
  void set_folders(MatchFolders folders);  // the recordings or archive folder moved
  void set_share_games(bool on);       // send the multi-cam copy after each game
  void signed_in();  // after the UI signed in: start working again
  std::string status() const;
  // LAN Mode: whether the server is on this network, what still has to go there, and since when it's
  // switched on (by the server's clock, 0 = off), also if this PC is somewhere else.
  struct Lan { bool on = false; int waiting = 0; int64_t waiting_bytes = 0, party = 0; };
  Lan lan() const;

 private:
  enum class Step { Nothing, Did, Wait };  // Wait: couldn't now, try again later
  void heart();
  void work();
  void straight();
  void tell_played(ServerApi& api, const MatchFolders& folders);
  Step send_originals(ServerApi& api, const MatchFolders& folders);
  int time_lan(ServerApi& api);
  bool find_server(const ServerApi& api, const std::vector<std::string>& hosts, int port);
  bool made_in_lan_mode(const Session& s) const;
  bool edit_extra(const fs::path& file, const char* key, const nlohmann::json& value);
  Step answer_requests(ServerApi& api, const MatchFolders& folders);
  Step send_outbox(ServerApi& api, const MatchFolders& folders);
  Step send_games(ServerApi& api, const MatchFolders& folders);
  enum class Sent { Yes, Paused, Cancelled, Failed, Refused };
  // `original`: goes on while you play, only a little slower, for as long as the server is on this network.
  Sent push_file(ServerApi& api, const std::string& key, const std::string& id, const fs::path& file, int64_t chunk, std::string* err, bool original = false);
  bool begin(const std::string& key);  // about to work on this one; false if it was cancelled
  bool held() const { return stop_ || in_game_; }
  void set_status(std::string s);

  HWND notify_ = nullptr;
  TransferBoard* board_ = nullptr;
  MatchFolders folders_;
  std::thread heart_, work_, straight_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::atomic<bool> stop_{false};
  bool beat_now_ = false, work_now_ = false, straight_now_ = false;
  std::atomic<bool> lan_{false};         // the server is on this network and in LAN Mode
  std::atomic<bool> lan_seen_{false};    // it was on this network at some point since it was switched on
  std::atomic<int64_t> lan_since_{0};    // when it was switched on, on this PC's clock; 0 = never seen on
  std::atomic<int64_t> lan_party_{0};    // the same on the server's clock: tells one party from the next
  std::atomic<int> lan_waiting_{0};
  std::atomic<int64_t> lan_waiting_bytes_{0};
  std::atomic<bool> no_played_{false};   // an older server that doesn't know about it
  std::string state_ = "idle", game_id_, game_name_, match_key_;
  std::string current_;                // the transfer being worked on
  std::atomic<bool> in_game_{false};
  std::atomic<bool> halt_{false};      // stops the encode that's running
  std::atomic<bool> share_games_{true};
  std::atomic<bool> asked_signin_{false};
  std::string status_;
};

}  // namespace gl
