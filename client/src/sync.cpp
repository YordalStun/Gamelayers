#include "sync.h"
#include <objbase.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <memory>
#include <nlohmann/json.hpp>
#include <vector>
#include "crew.h"
#include "crew_hub.h"
#include "gl/json_safe.h"
#include "gl/log.h"
#include "gl/session.h"
#include "gl/version.h"
#include "guard.h"
#include "multicam.h"
#include "muxer.h"
#include "paths.h"
#include "server_link.h"

namespace gl {
namespace {
using json = nlohmann::json;
constexpr int64_t kKeepDays = 7;  // the server deletes copies after 7 days, so older ones aren't sent
constexpr const char* kCopyName = "multicam.mp4";
constexpr const char* kPlaying = "Paused while you play";

// Minutes to add to UTC for the time on this PC's clock.
int utc_offset_min() {
  TIME_ZONE_INFORMATION z{};
  const DWORD r = GetTimeZoneInformation(&z);
  return -(int)(z.Bias + (r == TIME_ZONE_ID_DAYLIGHT ? z.DaylightBias : r == TIME_ZONE_ID_STANDARD ? z.StandardBias : 0));
}
int64_t chunk_of(const json& reply) { return std::clamp<int64_t>(jint(reply, "chunk_bytes"), 1 << 20, 16 << 20); }
std::string dump(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }
}  // namespace

void SyncWorker::start(HWND notify, MatchFolders folders, TransferBoard* board) {
  notify_ = notify;
  board_ = board;
  folders_ = std::move(folders);
  stop_ = false;
  heart_ = std::thread([this] { guarded("Crew Clips presence", [this] { heart(); }); });
  work_ = std::thread([this] { guarded("Crew Clips sync", [this] { work(); }); });
}

void SyncWorker::set_folders(MatchFolders folders) {
  {
    std::lock_guard lk(mu_);
    folders_ = std::move(folders);
  }
  wake();
}

void SyncWorker::set_share_games(bool on) {
  if (share_games_.exchange(on) != on) wake();
}

void SyncWorker::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
    halt_ = true;
  }
  cv_.notify_all();
  if (heart_.joinable()) heart_.join();
  if (work_.joinable()) work_.join();
}

void SyncWorker::wake() {
  {
    std::lock_guard lk(mu_);
    work_now_ = true;
    if (board_ && !current_.empty() && board_->cancelled(current_)) halt_ = true;
  }
  cv_.notify_all();
}

void SyncWorker::signed_in() {
  asked_signin_ = false;
  {
    std::lock_guard lk(mu_);
    beat_now_ = true;
  }
  wake();
}

void SyncWorker::set_presence(const std::string& state, const std::string& game_id, const std::string& game_name, const std::string& match_key) {
  bool changed;
  {
    std::lock_guard lk(mu_);
    changed = state != state_ || match_key != match_key_ || game_id != game_id_;
    state_ = state;
    game_id_ = game_id;
    game_name_ = game_name;
    match_key_ = match_key;
    if (changed) beat_now_ = work_now_ = true;
    in_game_ = state == "in_game";
    if (in_game_) halt_ = true;
  }
  if (changed) cv_.notify_all();
}

std::string SyncWorker::status() const {
  std::lock_guard lk(mu_);
  return status_;
}

void SyncWorker::set_status(std::string s) {
  {
    std::lock_guard lk(mu_);
    if (s == status_) return;
    status_ = std::move(s);
  }
  PostMessageW(notify_, WM_SYNC_STATUS, 0, 0);
}

// ---------------------------------------------------------------- being online

void SyncWorker::heart() {
  int64_t rev = -1;
  bool said_hello = false;
  for (bool first = true;; first = false) {
    std::string state, game, name, key;
    {
      std::unique_lock lk(mu_);
      if (!first) cv_.wait_for(lk, std::chrono::seconds(30), [this] { return stop_ || beat_now_; });
      if (stop_ && !said_hello) return;
      beat_now_ = false;
      state = stop_ ? "offline" : state_;
      game = game_id_;
      name = game_name_;
      key = match_key_;
    }
    ServerApi api;
    if (api.open(nullptr) && api.has_credentials()) {
      const json b = {{"state", state}, {"game_id", game}, {"game_name", name}, {"match_key", key},
                      {"client_build", this_build().build}, {"utc_offset_min", utc_offset_min()}};
      // Closing: a quick goodbye so the crew sees it at once. A server out of reach mustn't hold up quitting.
      const auto r = api.call("POST", "/api/presence", dump(b), "application/json", state == "offline" ? 2500 : 15000);
      if (r.status == 200) {
        said_hello = true;
        const int64_t now = jint(parse_object(r.body), "rev");
        if (now != rev) {
          rev = now;
          PostMessageW(notify_, WM_SYNC_CREW, 0, 0);
          wake();  // perhaps a friend asked for something you've already said yes to
        }
      }
    }
    if (state == "offline") return;
  }
}

// ---------------------------------------------------------------- sending videos

bool SyncWorker::begin(const std::string& key) {
  std::lock_guard lk(mu_);
  current_ = key;
  halt_ = held();
  return !board_->cancelled(key);
}

// Sends `file` to an upload the server has made room for, from wherever it got to last time.
SyncWorker::Sent SyncWorker::push_file(ServerApi& api, const std::string& key, const std::string& id, const fs::path& file, int64_t chunk, std::string* err) {
  std::error_code ec;
  const int64_t bytes = (int64_t)fs::file_size(file, ec);
  if (ec) { *err = "the file isn't on this PC any more"; return Sent::Refused; }
  auto stopped = [&] { return board_->cancelled(key) ? Sent::Cancelled : Sent::Paused; };
  auto where = [&]() -> int64_t {
    auto q = api.call("GET", "/api/uploads/" + id);
    if (q.status == 200) return jint(parse_object(q.body), "offset");
    *err = reply_error(q);
    return q.status == 404 ? -404 : -1;
  };
  int64_t offset = where();
  if (offset == -404) return Sent::Refused;
  if (offset < 0) return Sent::Failed;
  std::ifstream in(file, std::ios::binary);
  std::string buf;
  int drops = 0;
  while (offset < bytes) {
    if (held() || board_->cancelled(key)) return stopped();
    const int64_t n = std::min(chunk, bytes - offset);
    buf.resize((size_t)n);
    in.clear();
    in.seekg(offset);
    in.read(buf.data(), n);
    if (in.gcount() != n) { *err = "couldn't read the file"; return Sent::Failed; }
    board_->state(key, Transfer::Running);
    auto r = api.call("PUT", "/api/uploads/" + id + "?offset=" + std::to_string(offset), buf, "application/octet-stream", 120'000, [&](size_t sent) {
      board_->progress(key, offset + (int64_t)sent, bytes);
      return !held() && !board_->cancelled(key);
    });
    if (held() || board_->cancelled(key)) return stopped();
    const auto j = parse_object(r.body);
    if ((r.status == 200 || r.status == 409) && j.contains("offset")) {
      const int64_t at = jint(j, "offset");
      if (r.status == 409 && jstr(j, "status") != "uploading" && at >= bytes) return Sent::Yes;  // it had arrived after all
      if (r.status == 200) drops = 0;
      else if (++drops > 5) { *err = reply_error(r); return Sent::Failed; }
      offset = at;
      board_->progress(key, offset, bytes);
      continue;
    }
    *err = reply_error(r);
    if (r.status == 404) return Sent::Refused;
    // The line dropped: what arrived counts. Look where to go on from, a few times.
    if ((r.status == 0 || r.status == 400 || r.status == 423) && ++drops <= 3) {
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, std::chrono::seconds(2 * drops), [this] { return held(); });
      lk.unlock();
      if (held()) return stopped();
      if (const int64_t at = where(); at >= 0) { offset = at; continue; }
    }
    return Sent::Failed;
  }
  return Sent::Yes;
}

// Clips friends asked for that you've said yes to: cut from your recording and sent in full quality.
SyncWorker::Step SyncWorker::answer_requests(ServerApi& api, const MatchFolders& folders) {
  const auto q = api.call("GET", "/api/requests");
  if (q.status != 200) return Step::Wait;
  const auto all = parse_object(q.body);
  bool waiting = false;  // one that can't go now doesn't hold up the others
  for (auto& x : jlist(all, "requests")) {
    const std::string st = jstr(x, "status");
    if (!jbool(x, "for_me") || !jbool(x, "owner_ok") || jstr(x, "kind") == "any" || (st != "pending" && st != "uploading")) continue;
    const int64_t id = jint(x, "id"), from = jint(x, "range_start_ms"), to = jint(x, "range_end_ms");
    const std::string key = "req:" + std::to_string(id);
    if (!board_->find(key)) {
      Transfer t;
      t.key = key;
      t.up = true;
      t.title = jstr(x, "game") + " " + format_duration(from) + " \u2013 " + format_duration(to);
      t.with = jstr(x, "requester_name");
      board_->put(t);
    }
    auto tell = [&](const char* what, const json& b) { return api.call("POST", std::format("/api/requests/{}/{}", id, what), dump(b)).status == 200; };
    const fs::path cut = paths::app_data() / L"crew" / L"sending" / widen(std::format("request-{}.mp4", id));
    std::error_code ec;
    auto give_up = [&](const char* what, const std::string& why) {
      const bool told = tell(what, json{{"approve", false}}) || tell("decision", json{{"approve", false}});
      fs::remove(cut, ec);
      if (why.empty()) board_->remove(key);
      else board_->state(key, Transfer::Failed, why);
      board_->forget_cancel(key);
      PostMessageW(notify_, WM_SYNC_CREW, 0, 0);
      return told ? Step::Did : Step::Wait;  // not told: once more, but not at once
    };
    if (!begin(key)) return give_up("decision", "");
    if (held()) { board_->state(key, Transfer::Paused, kPlaying); return Step::Wait; }

    const auto found = find_session(folders, jstr(x, "session_id"));
    if (!found || found->second.files.empty()) return give_up("unavailable", "That recording isn't on this PC any more");
    const auto& [dir, s] = *found;
    std::string err;
    if (!fs::exists(cut, ec)) {
      board_->state(key, Transfer::Preparing);
      const MediaFile* part = nullptr;  // one file, unless the game changed resolution part-way
      for (auto& f : s.files) if (from >= f.start_ms || !part) part = &f;
      const fs::path src = dir / widen(part->name), half = fs::path(cut.wstring() + L".part.mp4");
      if (!fs::exists(src, ec)) return give_up("unavailable", "That recording isn't on this PC any more");
      fs::create_directories(cut.parent_path(), ec);
      fs::remove(half, ec);
      if (!cut_clip(src, half, from - part->start_ms, to - part->start_ms, true, &err)) {
        fs::remove(half, ec);
        log_warn("cutting request {}: {}", id, err);
        return give_up("unavailable", "Couldn't cut that clip: " + err);
      }
      fs::rename(half, cut, ec);
    }
    json tracks = json::array();
    for (auto& t : s.tracks) tracks.push_back(t.name);
    auto u = api.call("POST", "/api/uploads", dump({{"kind", "full"}, {"request_id", id}, {"bytes", (int64_t)fs::file_size(cut, ec)}, {"session_id", s.id},
                                                    {"game_id", s.game_id}, {"game_name", s.game_name}, {"match_key", jstr(x, "match_key")}, {"start_utc", s.started_utc},
                                                    {"duration_ms", to - from}, {"range_start_ms", from}, {"range_end_ms", to}, {"tracks", tracks}}));
    if (u.status != 201 && u.status != 200) {
      board_->state(key, u.status == 0 ? Transfer::Paused : Transfer::Failed, reply_error(u));
      if (u.status == 413 || u.status == 409 || u.status == 403) return give_up("decision", reply_error(u));
      if (u.status == 0) return Step::Wait;
      waiting = true;
      continue;
    }
    const auto uj = parse_object(u.body);
    switch (push_file(api, key, jstr(uj, "id"), cut, chunk_of(uj), &err)) {
      case Sent::Yes:
        board_->state(key, Transfer::Done);
        fs::remove(cut, ec);
        log_info("sent the clip for request {}", id);
        return Step::Did;
      case Sent::Cancelled: return give_up("decision", "");
      case Sent::Paused: board_->state(key, Transfer::Paused, kPlaying); return Step::Wait;
      case Sent::Refused: waiting = true; break;  // the server dropped it: look again in a while
      case Sent::Failed: board_->state(key, Transfer::Paused, err + ". Trying again soon"); waiting = true; break;
    }
  }
  return waiting ? Step::Wait : Step::Nothing;
}

// Clips you picked yourself.
SyncWorker::Step SyncWorker::send_outbox(ServerApi& api, const MatchFolders& folders) {
  bool waiting = false;
  for (auto item : load_outbox()) {
    const std::string key = item.key;
    if (!board_->find(key)) {  // left over from last time the app ran
      Transfer t;
      t.key = key;
      t.up = true;
      t.title = item.title.empty() ? item.game : item.title;
      board_->put(t);
    }
    auto finish = [&](Transfer::State s, const std::string& note) {
      drop_from_outbox(key);
      if (s == Transfer::Done || !note.empty()) board_->state(key, s, note);
      else board_->remove(key);
      board_->forget_cancel(key);
      PostMessageW(notify_, WM_SYNC_CREW, 0, 0);
      return Step::Did;
    };
    auto take_back = [&] {
      if (!item.upload_id.empty()) api.call("DELETE", "/api/uploads/" + item.upload_id);
      return finish(Transfer::Failed, "");
    };
    if (!begin(key)) return take_back();
    if (held()) { board_->state(key, Transfer::Paused, kPlaying); return Step::Wait; }
    std::error_code ec;
    fs::path file = widen(item.file);
    if (!fs::exists(file, ec))  // its match went to the archive since
      if (auto at = find_session(folders, item.session_id)) file = at->first / file.filename();
    const int64_t bytes = (int64_t)fs::file_size(file, ec);
    if (ec || bytes <= 0) return finish(Transfer::Failed, "That clip isn't on this PC any more");
    std::string err;
    int64_t chunk = 8 << 20;
    if (item.upload_id.empty()) {
      json b = {{"kind", "clip"}, {"bytes", bytes}, {"title", item.title}, {"session_id", item.session_id}, {"game_id", item.game_id}, {"game_name", item.game},
                {"match_key", item.match_key}, {"start_utc", item.start_utc}, {"duration_ms", item.duration_ms}, {"range_start_ms", item.range_start_ms},
                {"range_end_ms", item.range_end_ms}};
      if (item.request_id) b["request_id"] = item.request_id;
      auto u = api.call("POST", "/api/uploads", dump(b));
      if (u.status != 201 && u.status != 200) {
        if (u.status >= 400 && u.status < 500 && u.status != 401 && u.status != 429) return finish(Transfer::Failed, reply_error(u));
        board_->state(key, Transfer::Paused, reply_error(u) + ". Trying again soon");
        if (u.status == 0) return Step::Wait;
        waiting = true;
        continue;
      }
      const auto uj = parse_object(u.body);
      item.upload_id = jstr(uj, "id");
      chunk = chunk_of(uj);
      add_to_outbox(item);
    }
    switch (push_file(api, key, item.upload_id, file, chunk, &err)) {
      case Sent::Yes: log_info("shared a clip"); return finish(Transfer::Done, "");
      case Sent::Cancelled: return take_back();
      case Sent::Paused: board_->state(key, Transfer::Paused, kPlaying); return Step::Wait;
      case Sent::Refused:
        if (item.request_id) return finish(Transfer::Failed, "They don't need it any more");
        item.upload_id.clear();  // the server let go of it (kept too long): start over
        add_to_outbox(item);
        waiting = true;
        break;
      case Sent::Failed: board_->state(key, Transfer::Paused, err + ". Trying again soon"); waiting = true; break;
    }
  }
  return waiting ? Step::Wait : Step::Nothing;
}

// The 720p copy of each finished game, newest first, so friends can watch your view.
SyncWorker::Step SyncWorker::send_games(ServerApi& api, const MatchFolders& folders) {
  if (!share_games_) return Step::Nothing;
  std::error_code ec;
  for (const auto& dir : match_dirs(folders)) {
    if (held()) return Step::Wait;
    const auto file = dir / L"session.json";
    auto s = load_session(file);
    if (!s || s->state == SessionState::Recording || s->files.empty()) continue;
    const auto started = parse_utc_iso(s->started_utc);
    if (!started || unix_ms() - *started > kKeepDays * 86'400'000LL) continue;
    json mc = s->extra.contains("multicam") && s->extra["multicam"].is_object() ? s->extra["multicam"] : json::object();
    const std::string st = jstr(mc, "status");
    if (st == "uploaded" || st == "skipped") continue;
    const fs::path src = dir / widen(s->files.front().name), copy = dir / kCopyName;
    if (!fs::exists(copy, ec) && (src.extension() != ".mp4" || !fs::exists(src, ec))) continue;

    const std::string key = "game:" + s->id;
    auto remember = [&] {  // the session may have changed on disk since (a clip, a mark): only touch our part
      auto now = load_session(file);
      if (!now) return false;
      now->extra["multicam"] = mc;
      return save_session(file, *now);
    };
    auto skip = [&](const std::string& why) {
      mc["status"] = "skipped";
      mc["reason"] = why;
      const bool kept = remember();
      fs::remove(copy, ec);
      if (why == "cancelled") board_->remove(key);
      else board_->state(key, Transfer::Failed, why);
      board_->forget_cancel(key);
      return kept ? Step::Did : Step::Wait;
    };
    if (!board_->find(key)) {
      Transfer t;
      t.key = key;
      t.up = true;
      t.title = s->game_name;
      t.with = "your view, 720p";
      board_->put(t);
    }
    auto cancel = [&] {
      if (auto id = jstr(mc, "upload_id"); !id.empty()) api.call("DELETE", "/api/uploads/" + id);
      return skip("cancelled");
    };
    if (!begin(key)) return cancel();
    if (!fs::exists(copy, ec)) {
      board_->state(key, Transfer::Preparing);
      set_status("Making the multi-cam copy of " + s->game_name + "\u2026");
      std::string err;
      const bool ok = make_multicam_copy(src, copy, halt_, [&](double p) { board_->progress(key, (int64_t)(p * 1000), 1000); }, &err);
      if (board_->cancelled(key)) return cancel();
      if (!ok) {
        log_warn("multicam copy of {}: {}", s->id, err);
        if (err.rfind("stopped", 0) != 0) return skip(err);
        board_->state(key, Transfer::Paused, kPlaying);
        return Step::Wait;
      }
    }
    const int64_t bytes = (int64_t)fs::file_size(copy, ec);
    std::string id = jstr(mc, "upload_id");
    if (id.empty()) {
      auto r = api.call("POST", "/api/uploads", dump({{"kind", "multicam"}, {"bytes", bytes}, {"session_id", s->id}, {"game_id", s->game_id}, {"game_name", s->game_name},
                                                      {"match_key", jstr(s->extra, "match_key")}, {"start_utc", s->started_utc},
                                                      {"duration_ms", s->duration_ms()}, {"tracks", json::array({"Full mix"})}}));
      if (r.status == 413) return skip(reply_error(r));
      if (r.status != 201) {
        board_->state(key, Transfer::Paused, reply_error(r));
        set_status(reply_error(r));
        return Step::Wait;
      }
      const auto j = parse_object(r.body);
      id = jstr(j, "id");
      mc["upload_id"] = id;
      mc["chunk_bytes"] = chunk_of(j);
      mc["status"] = "uploading";
      remember();
    }
    set_status("Sending your view of " + s->game_name);
    std::string err;
    const auto sent = push_file(api, key, id, copy, std::clamp<int64_t>(jint(mc, "chunk_bytes"), 1 << 20, 16 << 20), &err);
    switch (sent) {
      case Sent::Yes:
        mc["status"] = "uploaded";
        mc["bytes"] = bytes;
        if (!remember()) return Step::Wait;
        fs::remove(copy, ec);
        board_->state(key, Transfer::Done);
        log_info("uploaded multi-cam copy of {} ({})", s->id, format_bytes((uint64_t)bytes));
        set_status("");
        return Step::Did;
      case Sent::Cancelled: return cancel();
      case Sent::Paused: board_->state(key, Transfer::Paused, kPlaying); return Step::Wait;
      case Sent::Refused:  // expired or removed on the server: start over
        mc.erase("upload_id");
        remember();
        return Step::Wait;
      case Sent::Failed:
        board_->state(key, Transfer::Paused, err + ". Trying again soon");
        set_status("Upload paused: " + err);
        return Step::Wait;
    }
  }
  return Step::Nothing;
}

void SyncWorker::work() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  for (;;) {
    MatchFolders folders;
    {
      std::unique_lock lk(mu_);
      current_.clear();
      cv_.wait_for(lk, std::chrono::seconds(30), [this] { return stop_ || work_now_; });
      if (stop_) break;
      work_now_ = false;
      folders = folders_;
    }
    if (in_game_) continue;  // never encode or upload during a game
    ServerApi api;
    if (!api.open(nullptr)) continue;  // not part of a crew yet
    if (!api.has_credentials()) {
      if (!asked_signin_.exchange(true)) PostMessageW(notify_, WM_SYNC_SIGNIN, 0, 0);
      set_status("sign in to share games");
      continue;
    }
    // What people are waiting for first. One thing at a time, then look again.
    // Something that can't go right now is tried again in half a minute.
    const Step a = answer_requests(api, folders);
    const Step b = a == Step::Did || held() ? Step::Wait : send_outbox(api, folders);
    const Step c = a == Step::Did || b == Step::Did || held() ? Step::Wait : send_games(api, folders);
    if (a == Step::Did || b == Step::Did || c == Step::Did) wake();
    else if (c == Step::Nothing) set_status("");
  }
  CoUninitialize();
}

}  // namespace gl
