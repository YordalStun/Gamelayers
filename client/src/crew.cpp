#include "crew.h"
#include <algorithm>
#include <format>
#include <fstream>
#include "gl/json_safe.h"
#include "gl/log.h"
#include "gl/session.h"
#include "muxer.h"
#include "paths.h"
#include "server_link.h"

namespace gl {
using nlohmann::json;

namespace {

int64_t i64(const json& j, const char* k) {
  auto it = j.find(k);
  return it != j.end() && it->is_number() ? it->get<int64_t>() : 0;
}
std::string str(const json& j, const char* k) {
  auto it = j.find(k);
  return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

bool open_api(ServerApi& api, std::string* err) {
  if (!api.open(err)) return false;
  if (!api.has_credentials()) {
    if (err) *err = "sign in to the friend server first (Settings \u203a Friend server)";
    return false;
  }
  return true;
}

// Uploads `file` to an upload id, resuming from wherever the server got to.
bool push_file(ServerApi& api, const std::string& id, const fs::path& file, int64_t chunk,
               const std::function<bool()>& cancel, const std::function<void(double)>& progress, std::string* err) {
  std::error_code ec;
  const int64_t bytes = (int64_t)fs::file_size(file, ec);
  auto q = api.call("GET", "/api/uploads/" + id);
  int64_t offset = q.status == 200 ? i64(parse_object(q.body), "offset") : 0;
  std::ifstream in(file, std::ios::binary);
  std::string buf;
  while (offset < bytes) {
    if (cancel && cancel()) { if (err) *err = "stopped"; return false; }
    const int64_t n = std::min(chunk, bytes - offset);
    buf.resize((size_t)n);
    in.seekg(offset);
    in.read(buf.data(), n);
    auto r = api.call("PUT", "/api/uploads/" + id + "?offset=" + std::to_string(offset), buf, "application/octet-stream", 120'000);
    auto j = parse_object(r.body);
    if ((r.status != 200 && r.status != 409) || !j.contains("offset")) {
      if (err) *err = reply_error(r);
      return false;
    }
    offset = i64(j, "offset");
    if (progress) progress(0.5 + 0.5 * (double)offset / (double)std::max<int64_t>(1, bytes));
  }
  return true;
}

std::optional<std::pair<fs::path, Session>> find_session(const fs::path& root, const std::string& id) {
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
       it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) break;
    if (it.depth() > 2) { it.disable_recursion_pending(); continue; }
    if (it->path().filename() != L"session.json") continue;
    auto s = load_session(it->path());
    if (s && s->id == id) return std::make_pair(it->path().parent_path(), *s);
  }
  return std::nullopt;
}

}  // namespace

CrewData fetch_crew() {
  CrewData d;
  ServerApi api;
  std::string err;
  if (!api.open(&err)) {
    d.error = "No friend server yet. Import the setup file your friend sent you in Settings \u203a Friend server.";
    return d;
  }
  d.configured = true;
  if (!api.has_credentials()) {
    d.error = "Sign in to your friend server in Settings \u203a Friend server.";
    return d;
  }
  d.me = api.username();
  auto me = api.call("GET", "/api/me");
  if (me.status != 200) {
    d.error = "Can't reach the friend server: " + reply_error(me);
    return d;
  }
  auto mj = parse_object(me.body);
  d.cap_bytes = i64(mj, "weekly_cap_bytes");
  d.used_bytes = i64(mj, "used_bytes");
  d.week_resets_utc = str(mj, "week_resets_utc");
  d.group = str(mj, "group");
  if (d.me.empty()) d.me = str(mj, "username");

  auto g = api.call("GET", "/api/group");
  if (g.status == 404) {
    d.error = "You're not in a group yet. Ask your friend for an invite code.";
    return d;
  }
  if (g.status != 200) {
    d.error = "Friend server: " + reply_error(g);
    return d;
  }
  auto gj = parse_object(g.body);
  if (auto it = gj.find("members"); it != gj.end() && it->is_array())
    for (auto& m : *it) {
      if (!m.is_object()) continue;
      CrewMember c;
      c.name = str(m, "username");
      c.role = str(m, "role");
      c.state = str(m, "state");
      c.game_id = str(m, "game_id");
      c.build_ok = m.value("build_matches", true) || c.state == "offline";
      d.members.push_back(std::move(c));
    }
  auto v = api.call("GET", "/api/multicam?match_key=");
  if (v.status == 200) {
    auto vj = parse_object(v.body);
    if (auto it = vj.find("videos"); it != vj.end() && it->is_array())
      for (auto& x : *it) {
        if (!x.is_object()) continue;
        CrewVideo c;
        c.id = str(x, "id");
        c.owner = str(x, "owner");
        c.session_id = str(x, "session_id");
        c.game_id = str(x, "game_id");
        c.match_key = str(x, "match_key");
        c.start_utc = str(x, "start_utc");
        c.kind = str(x, "kind");
        c.duration_ms = i64(x, "duration_ms");
        c.bytes = i64(x, "bytes");
        c.range_start_ms = i64(x, "range_start_ms");
        c.range_end_ms = i64(x, "range_end_ms");
        d.videos.push_back(std::move(c));
      }
  }
  auto r = api.call("GET", "/api/requests");
  if (r.status == 200) {
    auto rj = parse_object(r.body);
    if (auto it = rj.find("requests"); it != rj.end() && it->is_array())
      for (auto& x : *it) {
        if (!x.is_object()) continue;
        CrewRequest c;
        c.id = i64(x, "id");
        c.requester = str(x, "requester");
        c.owner = str(x, "owner");
        c.session_id = str(x, "session_id");
        c.match_key = str(x, "match_key");
        c.status = str(x, "status");
        c.upload_id = str(x, "upload_id");
        c.created_utc = str(x, "created_utc");
        c.range_start_ms = i64(x, "range_start_ms");
        c.range_end_ms = i64(x, "range_end_ms");
        c.est_bytes = i64(x, "est_bytes");
        c.for_me = x.value("for_me", false);
        d.requests.push_back(std::move(c));
      }
  }
  d.ok = true;
  return d;
}

fs::path crew_cache_file(const std::string& upload_id) {
  std::string safe;
  for (char c : upload_id)
    if (std::isalnum((unsigned char)c)) safe += c;
  return paths::app_data() / L"crew" / widen(safe + ".mp4");
}

bool download_crew_video(const CrewVideo& v, const std::function<bool()>& cancel,
                         const std::function<void(double)>& progress, std::string* err) {
  fs::path dst = crew_cache_file(v.id);
  std::error_code ec;
  if (fs::exists(dst, ec) && (int64_t)fs::file_size(dst, ec) == v.bytes) return true;
  fs::create_directories(dst.parent_path(), ec);
  ServerApi api;
  if (!open_api(api, err)) return false;
  return api.download("/api/uploads/" + v.id + "/media", dst, cancel,
                      [&](uint64_t done, uint64_t total) {
                        if (progress) progress(total ? (double)done / (double)total : 0.0);
                      },
                      err);
}

bool request_full_quality(const CrewVideo& from, int64_t start_ms, int64_t end_ms, std::string* err) {
  ServerApi api;
  if (!open_api(api, err)) return false;
  // About 60 Mbit/s at full quality plus audio: a rough size so the owner knows what they're sending.
  int64_t est = (end_ms - start_ms) * 60'000'000LL / 8 / 1000;
  json b = {{"owner", from.owner}, {"session_id", from.session_id}, {"match_key", from.match_key},
            {"range_start_ms", start_ms}, {"range_end_ms", end_ms}, {"est_bytes", est}};
  auto r = api.call("POST", "/api/requests", b.dump());
  if (r.status != 201) {
    if (err) *err = reply_error(r);
    return false;
  }
  return true;
}

bool answer_full_quality(const CrewRequest& r, bool approve, const fs::path& recordings_root,
                         const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                         std::string* err) {
  ServerApi api;
  if (!open_api(api, err)) return false;
  auto decide = [&](bool yes) {
    auto d = api.call("POST", std::format("/api/requests/{}/decision", r.id), json{{"approve", yes}}.dump());
    if (d.status != 200) {
      if (err) *err = reply_error(d);
      return false;
    }
    return true;
  };
  if (!approve) return decide(false);

  if (r.status == "awaiting_owner") return decide(true);  // already uploaded, just say yes
  auto found = find_session(recordings_root, r.session_id);
  if (!found || found->second.files.empty()) {
    if (err) *err = "that recording isn't on this PC any more";
    return false;
  }
  auto& [dir, s] = *found;
  const fs::path src = dir / widen(s.files.front().name);
  const fs::path cut = dir / widen(std::format("request-{}.mp4", r.id));
  std::error_code ec;
  if (!fs::exists(cut, ec)) {
    if (progress) progress(0.05);
    if (!cut_clip(src, cut, r.range_start_ms, r.range_end_ms, true, err)) return false;
  }
  if (progress) progress(0.5);
  const int64_t bytes = (int64_t)fs::file_size(cut, ec);
  std::string id = r.upload_id;
  int64_t chunk = 8 << 20;
  if (id.empty()) {
    json tracks = json::array();
    for (auto& t : s.tracks) tracks.push_back(t.name);
    json b = {{"kind", "full"}, {"request_id", r.id}, {"bytes", bytes}, {"session_id", s.id}, {"game_id", s.game_id},
              {"match_key", r.match_key}, {"start_utc", s.started_utc}, {"duration_ms", r.range_end_ms - r.range_start_ms},
              {"range_start_ms", r.range_start_ms}, {"range_end_ms", r.range_end_ms}, {"tracks", tracks}};
    auto u = api.call("POST", "/api/uploads", b.dump());
    if (u.status != 201) {
      if (err) *err = reply_error(u);
      return false;
    }
    auto j = parse_object(u.body);
    id = str(j, "id");
    chunk = std::clamp<int64_t>(i64(j, "chunk_bytes"), 1 << 20, 16 << 20);
  }
  if (!push_file(api, id, cut, chunk, cancel, progress, err)) return false;
  if (!decide(true)) return false;
  fs::remove(cut, ec);
  log_info("sent full quality for request {} ({})", r.id, format_bytes((uint64_t)bytes));
  return true;
}

}  // namespace gl
