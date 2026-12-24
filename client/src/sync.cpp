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
#include "gl/lan.h"
#include "gl/match.h"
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
constexpr double kInGameBytesPerSecond = 50e6;  // originals while you play: room left on the cable for the game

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
  straight_ = std::thread([this] { guarded("Crew Clips originals", [this] { straight(); }); });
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
  if (straight_.joinable()) straight_.join();
}

void SyncWorker::wake() {
  {
    std::lock_guard lk(mu_);
    work_now_ = straight_now_ = true;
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

SyncWorker::Lan SyncWorker::lan() const { return {lan_, lan_waiting_, lan_waiting_bytes_, lan_party_}; }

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

// The server may be on this very network: ask around, then make sure it's the right one.
bool SyncWorker::find_server(const ServerApi& api, const std::vector<std::string>& hosts, int port) {
  auto right = [&](const LanRoute& r) {
    ServerApi there = api;
    there.go_to(r);
    return there.call("GET", "/api/version", {}, "application/json", 2500).status == 200;
  };
  for (auto& r : ask_lan(api.crew_tag(), {api.port(), kDefaultServerPort}))
    if (right(r)) { set_lan_route(r); return true; }
  // No answer, perhaps because of a firewall. Its own addresses then, where they could be on a network of ours.
  const auto mine = local_networks();
  auto start_of = [](const std::string& ip) { return ip.substr(0, ip.find('.', ip.find('.') + 1)); };
  for (auto& h : hosts) {
    if (stop_ || port <= 0 || std::none_of(mine.begin(), mine.end(), [&](auto& n) { return start_of(n.ip) == start_of(h); })) continue;
    if (right({h, port})) { set_lan_route(LanRoute{h, port}); return true; }
  }
  return false;
}

// How fast it is from here to the server, in Mbit/s: the owner sees who's connected well and who isn't.
// Timed from the first piece on, so finding each other doesn't count. A slow line isn't kept busy for more than five seconds.
int SyncWorker::time_lan(ServerApi& api) {
  const std::string body(8 << 20, 'x');
  LARGE_INTEGER f, a{}, b{};
  QueryPerformanceFrequency(&f);
  size_t first = 0, last = 0;
  const auto ms = [&] { QueryPerformanceCounter(&b); return (double)(b.QuadPart - a.QuadPart) * 1000 / (double)f.QuadPart; };
  const auto r = api.call("PUT", "/api/lan/test", body, "application/octet-stream", 8000, [&](size_t sent) {
    if (!first) { first = sent; QueryPerformanceCounter(&a); }
    last = sent;
    return !stop_ && ms() < 5000;
  });
  if (stop_ || !first || (r.status != 200 && last == body.size())) return 0;  // an older server doesn't have this
  return lan_mbps((int64_t)(last - first), ms());
}

void SyncWorker::heart() {
  int64_t rev = -1;
  std::string over;
  int mbps = 0;
  ULONGLONG timed = 0;
  bool said_hello = false;
  ULONGLONG looked = 0;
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
      json j;
      auto beat = [&] {
        json b = {{"state", state}, {"game_id", game}, {"game_name", name}, {"match_key", key},
                        {"client_build", this_build().build}, {"utc_offset_min", utc_offset_min()},
                        {"lan", api.nearby()}, {"lan_waiting", lan_waiting_.load()}, {"lan_waiting_bytes", lan_waiting_bytes_.load()}};
        if (timed) b["lan_mbps"] = mbps, b["lan_over"] = over;
        // Closing: a quick goodbye so the crew sees it at once. A server out of reach mustn't hold up quitting.
        auto r = api.call("POST", "/api/presence", dump(b), "application/json", state == "offline" ? 2500 : 15000);
        j = parse_object(r.body);
        return r.status;
      };
      int got = beat();
      const bool closing = state == "offline";
      if (got == 0 && lan_route() && !closing) {  // it left this network: the usual address again
        set_lan_route({});
        if (api.open(nullptr)) got = beat();
      }
      if (got == 200 && lan_route() && !jbool(j, "lan_mode")) set_lan_route({});
      // In LAN Mode, or out of reach (from inside many routers can't reach their own outside address): look for it here.
      if (!closing && !jbool(j, "lan") && (got == 0 || (got == 200 && jbool(j, "lan_mode"))) && (!looked || GetTickCount64() - looked > 25'000)) {
        looked = GetTickCount64();
        std::vector<std::string> hosts;
        for (auto& h : jlist(j, "lan_hosts")) if (h.is_string()) hosts.push_back(h.get<std::string>());
        if (find_server(api, hosts, (int)jint(j, "lan_port")) && api.open(nullptr)) got = beat();
      }
      const bool lan = got == 200 && jbool(j, "lan");
      if (!lan) timed = 0;
      // Once when it's found, and now and then when nothing else is on its way.
      else if (!closing && (!timed || (state != "in_game" && !lan_waiting_ && GetTickCount64() - timed > 10 * 60'000))) {
        const auto at = lan_route();
        over = lan_over(at ? at->host : api.host());
        mbps = time_lan(api);
        timed = GetTickCount64();
        log_info("LAN Mode: about {} Mbit/s to the server{}", mbps, over.empty() ? "" : " (" + over + ")");
        if (!stop_) beat();
      }
      if (got == 200) lan_party_ = jbool(j, "lan_mode") ? jint(j, "lan_since_ms") : 0;
      if (got == 200 && jbool(j, "lan_mode"))  // the server's clock and this PC's may differ
        lan_since_ = std::max<int64_t>(1, jint(j, "lan_since_ms") + unix_ms() - (j.contains("now_ms") ? jint(j, "now_ms") : unix_ms()));
      else if (got == 200) { lan_since_ = 0; lan_seen_ = false; }
      if (lan) lan_seen_ = true;
      if (lan_.exchange(lan) != lan) {
        log_info("LAN Mode: {}", lan ? "on, and the server is on this network" : "off, or the server isn't on this network");
        PostMessageW(notify_, WM_SYNC_STATUS, 0, 0);
        wake();
      }
      if (got == 200) {
        said_hello = true;
        const int64_t now = jint(j, "rev");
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
SyncWorker::Sent SyncWorker::push_file(ServerApi& api, const std::string& key, const std::string& id, const fs::path& file, int64_t chunk, std::string* err, bool original) {
  auto held = [this, original] { return original ? stop_ || !lan_ : this->held(); };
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
    const bool gently = original && in_game_;
    const auto t0 = GetTickCount64();
    const int64_t n = std::min(gently ? std::min<int64_t>(chunk, 4 << 20) : chunk, bytes - offset);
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
      if (gently) {
        const auto due = (ULONGLONG)((double)n / kInGameBytesPerSecond * 1000), took = GetTickCount64() - t0;
        std::unique_lock lk(mu_);
        if (took < due) cv_.wait_for(lk, std::chrono::milliseconds(due - took), [&] { return held(); });
      }
      continue;
    }
    *err = reply_error(r);
    if (r.status == 404) return Sent::Refused;
    // The line dropped: what arrived counts. Look where to go on from, a few times.
    if ((r.status == 0 || r.status == 400 || r.status == 423) && ++drops <= 3) {
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, std::chrono::seconds(2 * drops), [&] { return held(); });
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
    for (auto& t : track_names(s)) tracks.push_back(t);
    auto u = api.call("POST", "/api/uploads", dump({{"kind", "full"}, {"request_id", id}, {"bytes", (int64_t)fs::file_size(cut, ec)}, {"session_id", s.id},
                                                    {"game_id", s.game_id}, {"game_name", s.game_name}, {"match_key", jstr(x, "match_key")}, {"start_utc", s.started_utc},
                                                    {"duration_ms", to - from}, {"range_start_ms", from}, {"range_end_ms", to}, {"tracks", tracks},
                                                    {"lan", lan_ && made_in_lan_mode(s)}}));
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
    const fs::path copy = dir / kCopyName;
    std::vector<CopyPart> parts;  // more than one if the game changed its size
    for (auto& f : s->files) parts.push_back({dir / widen(f.name), f.start_ms});
    if (!fs::exists(copy, ec) && std::any_of(parts.begin(), parts.end(), [&](auto& p) { return p.file.extension() != ".mp4" || !fs::exists(p.file, ec); })) continue;
    const auto sounds = shared_tracks(*s);

    const std::string key = "game:" + s->id;
    auto remember = [&] { return edit_extra(file, "multicam", mc); };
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
      const bool ok = make_multicam_copy(parts, sounds, copy, halt_, [&](double p) { board_->progress(key, (int64_t)(p * 1000), 1000); }, &err);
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
      json names = json::array();
      for (auto& t : sounds) names.push_back(t.name);
      // A copy made by an older version has the full mix only.
      if (const auto mi = probe(copy); !mi || mi->audio_streams < (int)sounds.size()) names = json::array({"Full mix"});
      auto r = api.call("POST", "/api/uploads", dump({{"kind", "multicam"}, {"bytes", bytes}, {"session_id", s->id}, {"game_id", s->game_id}, {"game_name", s->game_name},
                                                      {"match_key", jstr(s->extra, "match_key")}, {"start_utc", s->started_utc},
                                                      {"duration_ms", s->duration_ms()}, {"tracks", names}, {"lan", lan_ && made_in_lan_mode(*s)}}));
      if (r.status == 413) return skip(reply_error(r));
      if (r.status != 201 && r.status != 200) {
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

// ---------------------------------------------------------------- what doesn't wait until you stop playing

// Changes our part of a match's file and nothing else: it may have changed on disk since (a clip, a mark).
bool SyncWorker::edit_extra(const fs::path& file, const char* key, const json& value) {
  return edit_session(file, [&](Session& now) { now.extra[key] = value; });
}

bool SyncWorker::made_in_lan_mode(const Session& s) const {
  if (s.extra.contains("lan")) return true;
  if (!lan_since_ || s.state == SessionState::Recording) return false;
  auto ended = parse_utc_iso(s.ended_utc);
  if (!ended) if (const auto began = parse_utc_iso(s.started_utc)) ended = *began + s.duration_ms();
  return ended && *ended >= lan_since_ - 5000;
}

// Who played which match, with score and moments: the crew panel next to a video. Small, so it goes at once.
void SyncWorker::tell_played(ServerApi& api, const MatchFolders& folders) {
  if (!share_games_ || no_played_) return;
  for (const auto& dir : match_dirs(folders)) {
    if (stop_) return;
    const auto file = dir / L"session.json";
    const auto s = load_session(file);
    if (!s || s->state == SessionState::Recording || s->files.empty()) continue;
    const auto began = parse_utc_iso(s->started_utc);
    if (!began) continue;
    if (unix_ms() - *began > kKeepDays * 86'400'000LL) break;  // newest first: the rest is older still
    json score = s->extra.contains("stats") && s->extra["stats"].is_object() ? s->extra["stats"] : json::object();
    if (dump(score).size() > 3500) score = {{"kills", score.value("kills", json())}, {"deaths", score.value("deaths", json())}, {"assists", score.value("assists", json())}};
    json moments = json::array();
    for (auto& m : s->markers)
      if (moments.size() < 600) {
        moments.push_back({{"t", m.time_ms}, {"label", safe_utf8(m.label.substr(0, 60))}, {"weight", m.weight}, {"source", to_string(m.source)}});
        if (const std::string kind = m.detail.is_object() ? jstr(m.detail, "kind") : ""; !kind.empty()) moments.back()["kind"] = kind;
      }
    json b = {{"session_id", s->id}, {"game_id", s->game_id}, {"game_name", s->game_name}, {"match_key", jstr(s->extra, "match_key")},
                    {"start_ms", *began}, {"duration_ms", s->duration_ms()}, {"score", score}, {"moments", moments}};
    if (const auto zero = game_clock_zero(s->markers)) b["zero_ms"] = *zero;  // lines it up with a friend's recording
    const std::string print = std::format("{:x}", std::hash<std::string>{}(dump(b)));
    if (jstr(s->extra, "played") == print) continue;
    const auto r = api.call("POST", "/api/played", dump(b));
    if (r.status == 404) { no_played_ = true; return; }
    if (r.status == 0 || r.status >= 500 || r.status == 401 || r.status == 429) return;  // next time
    if (r.status != 200) log_warn("telling the crew about {}: {}", s->id, reply_error(r));
    edit_extra(file, "played", print);
  }
}

// LAN Mode: the original recordings, as they are, the oldest first.
SyncWorker::Step SyncWorker::send_originals(ServerApi& api, const MatchFolders& folders) {
  struct Todo { fs::path dir; Session s; json lan; };
  std::vector<Todo> todo;
  std::error_code ec;
  int64_t left = 0;
  for (const auto& dir : match_dirs(folders)) {
    const auto file = dir / L"session.json";
    auto s = load_session(file);
    if (!s || s->state == SessionState::Recording || s->files.empty()) continue;
    if (const auto began = parse_utc_iso(s->started_utc); began && unix_ms() - *began > 14 * 86'400'000LL) break;
    json lan = s->extra.contains("lan") && s->extra["lan"].is_object() ? s->extra["lan"] : json::object();
    if (jstr(lan, "status").empty()) {
      // Only a PC that's at the party holds on to its recordings, not a friend who plays along from home.
      if (!share_games_ || !lan_seen_ || !made_in_lan_mode(*s)) continue;
      lan = {{"status", "waiting"}, {"parts", json::object()}};  // from here on nothing deletes or shrinks it before it's sent
      if (!edit_extra(file, "lan", lan)) continue;
    }
    s->extra["lan"] = lan;
    if (!waits_for_lan(*s, unix_ms())) continue;
    for (auto& f : s->files)
      if (!lan["parts"].is_object() || jstr(lan["parts"].value(f.name, json::object()), "status") != "sent")
        if (const auto n = fs::file_size(dir / widen(f.name), ec); !ec) left += (int64_t)n;
    todo.push_back({dir, std::move(*s), lan});
  }
  std::reverse(todo.begin(), todo.end());
  const bool news = lan_waiting_.exchange((int)todo.size()) != (int)todo.size();
  lan_waiting_bytes_ = left;
  if (news) {
    {
      std::lock_guard lk(mu_);
      beat_now_ = true;
    }
    cv_.notify_all();
    PostMessageW(notify_, WM_SYNC_STATUS, 0, 0);
  }
  if (!lan_) return Step::Nothing;

  for (auto& [dir, s, lan] : todo) {
    const auto file = dir / L"session.json";
    const std::string key = "lan:" + s.id;
    if (!lan["parts"].is_object()) lan["parts"] = json::object();
    if (!board_->find(key)) {
      Transfer t;
      t.key = key;
      t.up = true;
      t.title = s.game_name;
      t.with = "your view, full quality (LAN Mode)";
      board_->put(t);
    }
    auto over = [&](const char* status) {
      lan["status"] = status;
      const bool kept = edit_extra(file, "lan", lan);
      board_->forget_cancel(key);
      PostMessageW(notify_, WM_SYNC_CREW, 0, 0);
      return kept ? Step::Did : Step::Wait;
    };
    json tracks = json::array();
    for (auto& t : track_names(s)) tracks.push_back(t);
    int sent = 0;
    for (auto& f : s.files) {
      json& part = lan["parts"][f.name];
      if (!part.is_object()) part = json::object();
      if (jstr(part, "status") == "sent") { ++sent; continue; }
      if (board_->cancelled(key)) {
        if (auto id = jstr(part, "id"); !id.empty()) api.call("DELETE", "/api/uploads/" + id);
        board_->remove(key);
        return over("cancelled");
      }
      const fs::path src = dir / widen(f.name);
      const int64_t bytes = (int64_t)fs::file_size(src, ec);
      if (ec || bytes <= 0) { part["status"] = "missing"; continue; }
      // The server knows this file again if it already has some of it, or all.
      const auto u = api.call("POST", "/api/uploads", dump({{"kind", "game"}, {"lan", true}, {"bytes", bytes}, {"session_id", s.id}, {"game_id", s.game_id}, {"game_name", s.game_name},
                                                            {"match_key", jstr(s.extra, "match_key")}, {"start_utc", s.started_utc}, {"duration_ms", f.duration_ms},
                                                            {"range_start_ms", f.start_ms}, {"range_end_ms", f.start_ms + f.duration_ms}, {"tracks", tracks}}));
      const auto uj = parse_object(u.body);
      if (u.status != 200 && u.status != 201) {
        if (jstr(uj, "why") == "lan_off") {  // switched off just now
          board_->state(key, Transfer::Paused, "Waiting for LAN Mode");
          return Step::Wait;
        }
        const bool never = u.status >= 400 && u.status < 500 && u.status != 401 && u.status != 404 && u.status != 409 && u.status != 429;
        board_->state(key, never ? Transfer::Failed : Transfer::Paused, never ? reply_error(u) : reply_error(u) + ". Trying again soon");
        if (!never) return Step::Wait;
        part["status"] = "refused";
        continue;
      }
      part["id"] = jstr(uj, "id");
      lan["status"] = "uploading";
      edit_extra(file, "lan", lan);
      std::string err;
      const auto got = jstr(uj, "status") == "ready" ? Sent::Yes : push_file(api, key, jstr(uj, "id"), src, chunk_of(uj), &err, true);
      switch (got) {
        case Sent::Yes:
          part["status"] = "sent";
          edit_extra(file, "lan", lan);
          ++sent;
          log_info("LAN Mode: sent {} of {} ({})", f.name, s.id, format_bytes((uint64_t)bytes));
          break;
        case Sent::Cancelled:
          api.call("DELETE", "/api/uploads/" + jstr(uj, "id"));
          board_->remove(key);
          return over("cancelled");
        case Sent::Paused: board_->state(key, Transfer::Paused, "Waiting for LAN Mode"); return Step::Wait;
        case Sent::Refused:
        case Sent::Failed: board_->state(key, Transfer::Paused, err + ". Trying again soon"); return Step::Wait;
      }
    }
    if (sent) board_->state(key, Transfer::Done);
    else board_->state(key, Transfer::Failed, "The recording isn't on this PC any more");
    return over(sent ? "uploaded" : "failed");
  }
  return Step::Nothing;
}

void SyncWorker::straight() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // a game that's running comes first
  bool again = false;
  for (;;) {
    MatchFolders folders;
    {
      std::unique_lock lk(mu_);
      if (!again) cv_.wait_for(lk, std::chrono::seconds(30), [this] { return stop_ || straight_now_; });
      if (stop_) break;
      straight_now_ = false;
      folders = folders_;
    }
    again = false;
    ServerApi api;
    if (!api.open(nullptr) || !api.has_credentials()) continue;
    tell_played(api, folders);
    if (stop_) break;
    if (lan_since_ || lan_waiting_ || lan_) again = send_originals(api, folders) == Step::Did;
  }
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
