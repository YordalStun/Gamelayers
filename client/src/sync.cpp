#include "sync.h"
#include <objbase.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include <vector>
#include "gl/json_safe.h"
#include "gl/log.h"
#include "gl/session.h"
#include "gl/version.h"
#include "multicam.h"
#include "server_link.h"
#include "guard.h"

namespace gl {
namespace {
using json = nlohmann::json;
constexpr int64_t kKeepDays = 7;  // the server deletes copies after 7 days, so older ones aren't sent
constexpr const char* kCopyName = "multicam.mp4";
}  // namespace

void SyncWorker::start(HWND notify, fs::path recordings) {
  notify_ = notify;
  root_ = std::move(recordings);
  stop_ = false;
  th_ = std::thread([this] { guarded("friend server sync", [this] { run(); }); });
}

void SyncWorker::set_root(fs::path recordings) {
  {
    std::lock_guard lk(mu_);
    root_ = std::move(recordings);
  }
  wake();
}

void SyncWorker::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  in_game_ = true;  // cancels a running encode
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void SyncWorker::wake() {
  {
    std::lock_guard lk(mu_);
    woken_ = true;
  }
  cv_.notify_all();
}

void SyncWorker::signed_in() {
  asked_signin_ = false;
  wake();
}

void SyncWorker::set_presence(const std::string& state, const std::string& game_id, const std::string& match_key) {
  bool changed;
  {
    std::lock_guard lk(mu_);
    changed = state != state_ || match_key != match_key_;
    state_ = state;
    game_id_ = game_id;
    match_key_ = match_key;
  }
  in_game_ = state == "in_game";
  if (changed) wake();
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

void SyncWorker::run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  std::unique_ptr<ServerApi> api;
  int64_t last_presence = 0;
  for (;;) {
    {
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, std::chrono::seconds(30), [this] { return stop_ || woken_; });
      if (stop_) break;
      woken_ = false;
    }
    if (!api) {
      auto a = std::make_unique<ServerApi>();
      if (!a->open(nullptr)) continue;  // not set up yet
      api = std::move(a);
    }
    if (!api->has_credentials()) {
      // Re-read: the UI may have signed in with its own ServerApi.
      auto a = std::make_unique<ServerApi>();
      if (a->open(nullptr) && a->has_credentials()) api = std::move(a);
      else {
        if (!asked_signin_.exchange(true)) PostMessageW(notify_, WM_SYNC_SIGNIN, 0, 0);
        set_status("Friend server: sign in to share games");
        continue;
      }
    }
    // Presence: friends see who is in a game, and live multi-cam needs it.
    std::string state, game, key;
    {
      std::lock_guard lk(mu_);
      state = state_;
      game = game_id_;
      key = match_key_;
    }
    if (steady_ms() - last_presence > 25'000) {
      json b = {{"state", state}, {"game_id", game}, {"match_key", key}, {"client_build", this_build().build}};
      auto r = api->call("POST", "/api/presence", b.dump());
      if (r.status == 200) last_presence = steady_ms();
      else if (r.status == 401 && !api->has_credentials()) continue;
    }
    if (in_game_) continue;  // never encode or upload during a game

    // One session at a time, newest first.
    std::vector<fs::path> dirs;
    std::error_code ec;
    fs::path root;
    {
      std::lock_guard lk(mu_);
      root = root_;
    }
    for (auto& e : fs::directory_iterator(root, ec))
      if (e.is_directory()) dirs.push_back(e.path());
    std::sort(dirs.rbegin(), dirs.rend());
    for (const auto& dir : dirs) {
      if (stop_ || in_game_) break;
      auto file = dir / L"session.json";
      auto s = load_session(file);
      if (!s || s->state == SessionState::Recording || s->files.empty()) continue;
      auto started = parse_utc_iso(s->started_utc);
      if (!started || unix_ms() - *started > kKeepDays * 86'400'000LL) continue;
      json mc = s->extra.contains("multicam") && s->extra["multicam"].is_object() ? s->extra["multicam"] : json::object();
      const std::string st = mc.value("status", "");
      if (st == "uploaded" || st == "skipped") continue;

      const fs::path src = dir / widen(s->files.front().name);
      const fs::path copy = dir / kCopyName;
      if (!fs::exists(copy)) {
        if (src.extension() != ".mp4" || !fs::exists(src)) continue;
        set_status("Making the multi-cam copy of " + s->game_name + "\u2026");
        std::string err;
        bool ok = make_multicam_copy(src, copy, in_game_, [&](double p) {
          set_status(std::format("Making the multi-cam copy: {}%", (int)(p * 100)));
        }, &err);
        if (!ok) {
          log_warn("multicam copy of {}: {}", s->id, err);
          if (err.rfind("stopped", 0) != 0) {
            mc["status"] = "skipped";
            mc["reason"] = err;
            s->extra["multicam"] = mc;
            save_session(file, *s);
          }
          break;
        }
      }
      const int64_t bytes = (int64_t)fs::file_size(copy, ec);
      std::string id = mc.value("upload_id", "");
      int64_t chunk = mc.value("chunk_bytes", int64_t{8 << 20});
      if (id.empty()) {
        json b = {{"kind", "multicam"}, {"bytes", bytes}, {"session_id", s->id}, {"game_id", s->game_id},
                  {"match_key", s->extra.value("match_key", "")}, {"start_utc", s->started_utc},
                  {"duration_ms", s->duration_ms()}, {"tracks", json::array({"Full mix"})}};
        auto r = api->call("POST", "/api/uploads", b.dump());
        if (r.status == 413) {
          mc["status"] = "skipped";
          mc["reason"] = reply_error(r);
          s->extra["multicam"] = mc;
          save_session(file, *s);
          continue;
        }
        if (r.status != 201) { set_status("Friend server: " + reply_error(r)); break; }
        auto j = parse_object(r.body);
        id = j.value("id", "");
        chunk = std::clamp<int64_t>(j.value("chunk_bytes", chunk), 1 << 20, 16 << 20);
        mc["upload_id"] = id;
        mc["chunk_bytes"] = chunk;
        mc["status"] = "uploading";
        s->extra["multicam"] = mc;
        save_session(file, *s);
      }
      // Resume from wherever the server got to.
      auto q = api->call("GET", "/api/uploads/" + id);
      if (q.status == 404) {  // expired or removed on the server: start over next time
        mc.erase("upload_id");
        s->extra["multicam"] = mc;
        save_session(file, *s);
        break;
      }
      int64_t offset = q.status == 200 ? parse_object(q.body).value("offset", int64_t{0}) : 0;
      std::ifstream in(copy, std::ios::binary);
      std::string buf;
      bool failed = false;
      while (offset < bytes && !stop_ && !in_game_) {
        const int64_t n = std::min(chunk, bytes - offset);
        buf.resize((size_t)n);
        in.seekg(offset);
        in.read(buf.data(), n);
        auto r = api->call("PUT", "/api/uploads/" + id + "?offset=" + std::to_string(offset), buf,
                           "application/octet-stream", 120'000);
        auto j = parse_object(r.body);
        if (r.status == 200 || r.status == 409) {
          if (!j.contains("offset") || !j["offset"].is_number_integer()) { failed = true; break; }
          offset = j["offset"].get<int64_t>();
          set_status(std::format("Uploading the multi-cam copy: {}%", (int)(offset * 100 / std::max<int64_t>(1, bytes))));
        } else {
          set_status("Upload paused: " + reply_error(r));
          failed = true;
          break;
        }
      }
      in.close();
      if (!failed && offset >= bytes) {
        mc["status"] = "uploaded";
        mc["bytes"] = bytes;
        s->extra["multicam"] = mc;
        save_session(file, *s);
        fs::remove(copy, ec);
        log_info("uploaded multi-cam copy of {} ({})", s->id, format_bytes(bytes));
        set_status("Friend server: up to date");
        wake();  // there may be more
      }
      break;
    }
  }
  CoUninitialize();
}

}  // namespace gl
