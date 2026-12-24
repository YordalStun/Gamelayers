#include "crew.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <mutex>
#include "gl/json_safe.h"
#include "gl/log.h"
#include "paths.h"
#include "server_link.h"

namespace gl {
using nlohmann::json;

int64_t jint(const json& j, const char* k) {
  if (!j.is_object()) return 0;
  auto it = j.find(k);
  if (it == j.end() || !it->is_number()) return 0;
  if (it->is_number_integer()) return it->get<int64_t>();
  const double v = it->get<double>();
  return std::isfinite(v) && std::abs(v) < 9e18 ? (int64_t)std::llround(v) : 0;
}
double jnum(const json& j, const char* k) {
  if (!j.is_object()) return 0;
  auto it = j.find(k);
  return it != j.end() && it->is_number() ? it->get<double>() : 0;
}
std::string jstr(const json& j, const char* k) {
  if (!j.is_object()) return {};
  auto it = j.find(k);
  return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool jbool(const json& j, const char* k, bool fallback) {
  if (!j.is_object()) return fallback;
  auto it = j.find(k);
  return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
const json& jlist(const json& j, const char* k) {
  static const json none = json::array();
  if (!j.is_object()) return none;
  auto it = j.find(k);
  return it != j.end() && it->is_array() ? *it : none;
}
const json& jobj(const json& j, const char* k) {
  static const json none = json::object();
  if (!j.is_object()) return none;
  auto it = j.find(k);
  return it != j.end() && it->is_object() ? *it : none;
}

const CrewVideo* CrewData::video(const std::string& id) const {
  for (auto& v : videos) if (v.id == id) return &v;
  return nullptr;
}
std::string CrewData::name_of(const std::string& username) const {
  for (auto& m : members) if (m.username == username) return m.name.empty() ? username : m.name;
  return username;
}

namespace {
bool open_api(ServerApi& api, std::string* err) {
  if (!api.open(err)) return false;
  if (!api.has_credentials()) {
    if (err) *err = "sign in on the Crew page first";
    return false;
  }
  return true;
}
}  // namespace

CrewData fetch_crew() {
  CrewData d;
  ServerApi api;
  std::string err;
  if (!load_server_state().configured) return d;
  d.configured = true;
  if (!api.open(&err)) { d.error = err; return d; }
  d.me = d.name = api.username();
  if (!api.has_credentials()) return d;
  d.signed_in = true;
  auto me = api.call("GET", "/api/me");
  if (me.status != 200) {
    d.error = reply_error(me);
    ServerApi again;  // a password that no longer works has been forgotten: ask for the new one
    d.signed_in = again.open(nullptr) && again.has_credentials();
    return d;
  }
  const auto mj = parse_object(me.body);
  d.me = jstr(mj, "username");
  d.name = jstr(mj, "name");
  if (d.name.empty()) d.name = d.me;
  d.is_admin = jbool(mj, "is_admin");
  d.must_change_password = jbool(mj, "must_change_password");
  d.invite = jstr(mj, "invite");
  d.cap_bytes = jint(mj, "weekly_cap_bytes");
  d.used_bytes = jint(mj, "used_bytes");
  d.group = jstr(mj, "group");
  if (auto n = jint(mj, "retention_days")) d.retention_days = (int)n;
  for (auto& p : jlist(mj, "pcs")) d.pcs.push_back({jbool(p, "this_pc"), jstr(p, "added_utc"), jstr(p, "expires_utc")});

  auto g = api.call("GET", "/api/group");
  if (g.status != 200) {
    d.error = g.status == 404 ? "You're not in a crew yet. Ask the owner for an invite." : reply_error(g);
    return d;
  }
  const auto gj = parse_object(g.body);
  for (auto& m : jlist(gj, "members")) {
    CrewMember c;
    c.username = jstr(m, "username");
    c.name = jstr(m, "name");
    if (c.name.empty()) c.name = c.username;
    c.role = jstr(m, "role");
    c.state = jstr(m, "state");
    c.game_id = jstr(m, "game_id");
    c.game = jstr(m, "game");
    c.since_utc = jstr(m, "since_utc");
    c.last_seen_utc = jstr(m, "last_seen_utc");
    c.build_ok = jbool(m, "build_matches", true) || c.state == "offline";
    c.lan = jbool(m, "lan");
    d.members.push_back(std::move(c));
  }
  const auto videos = api.call("GET", "/api/multicam");
  const auto vj = parse_object(videos.body);
  for (auto& x : jlist(vj, "videos")) {
    CrewVideo c;
    c.id = jstr(x, "id");
    c.owner = jstr(x, "owner");
    c.owner_name = jstr(x, "owner_name");
    if (c.owner_name.empty()) c.owner_name = c.owner;
    c.session_id = jstr(x, "session_id");
    c.game_id = jstr(x, "game_id");
    c.game = jstr(x, "game");
    c.match_key = jstr(x, "match_key");
    c.start_utc = jstr(x, "start_utc");
    c.kind = jstr(x, "kind");
    c.title = jstr(x, "title");
    c.duration_ms = jint(x, "duration_ms");
    c.bytes = jint(x, "bytes");
    c.range_start_ms = jint(x, "range_start_ms");
    c.range_end_ms = jint(x, "range_end_ms");
    c.shared_utc = jstr(x, "shared_utc");
    c.until_utc = jstr(x, "until_utc");
    c.lan = jbool(x, "lan");
    for (auto& t : jlist(x, "tracks")) c.tracks.push_back(t.is_string() ? t.get<std::string>() : "");
    if (!c.id.empty()) d.videos.push_back(std::move(c));
  }
  const auto requests = api.call("GET", "/api/requests");
  const auto rj = parse_object(requests.body);
  for (auto& x : jlist(rj, "requests")) {
    CrewRequest c;
    c.id = jint(x, "id");
    c.kind = jstr(x, "kind");
    c.requester = jstr(x, "requester");
    c.requester_name = jstr(x, "requester_name");
    c.owner = jstr(x, "owner");
    c.owner_name = jstr(x, "owner_name");
    c.session_id = jstr(x, "session_id");
    c.game_id = jstr(x, "game_id");
    c.game = jstr(x, "game");
    c.match_key = jstr(x, "match_key");
    c.start_utc = jstr(x, "start_utc");
    c.note = jstr(x, "note");
    c.status = jstr(x, "status");
    c.upload_id = jstr(x, "upload_id");
    c.created_utc = jstr(x, "created_utc");
    c.range_start_ms = jint(x, "range_start_ms");
    c.range_end_ms = jint(x, "range_end_ms");
    c.est_bytes = jint(x, "est_bytes");
    c.sent_bytes = jint(x, "sent_bytes");
    c.bytes = jint(x, "bytes");
    c.for_me = jbool(x, "for_me");
    c.mine = jbool(x, "mine");
    c.owner_ok = jbool(x, "owner_ok");
    d.requests.push_back(std::move(c));
  }
  d.ok = videos.status == 200 && requests.status == 200;
  if (!d.ok) d.error = reply_error(videos.status == 200 ? requests : videos);
  return d;
}

std::vector<CrewPlayed> read_played(const json& body) {
  std::vector<CrewPlayed> out;
  for (auto& x : jlist(body, "played")) {
    CrewPlayed p;
    p.owner = jstr(x, "owner");
    p.owner_name = jstr(x, "owner_name");
    if (p.owner_name.empty()) p.owner_name = p.owner;
    p.session_id = jstr(x, "session_id");
    p.game_id = jstr(x, "game_id");
    p.game = jstr(x, "game");
    p.match_key = jstr(x, "match_key");
    p.start_ms = jint(x, "start_ms");
    p.duration_ms = jint(x, "duration_ms");
    if (x.contains("zero_ms") && x["zero_ms"].is_number()) p.zero_ms = jint(x, "zero_ms");
    p.score = jobj(x, "score");
    for (auto& m : jlist(x, "moments")) {
      if (!m.is_object()) continue;
      p.moments.push_back({jint(m, "t"), jstr(m, "label"), jstr(m, "weight"), jstr(m, "source"), jstr(m, "kind")});
      if (p.moments.size() >= 1000) break;
    }
    out.push_back(std::move(p));
  }
  return out;
}

fs::path crew_cache_file(const std::string& upload_id) {
  std::string safe;
  for (char c : upload_id)
    if (std::isalnum((unsigned char)c)) safe += c;
  return paths::app_data() / L"crew" / widen(safe + ".mp4");
}

bool crew_cached(const CrewVideo& v) {
  // Finished downloads only: a half one has another name. The server may have made its
  // copy smaller since; the bigger one here is just as good.
  std::error_code ec;
  const auto f = crew_cache_file(v.id);
  return fs::exists(f, ec) && fs::file_size(f, ec) > 0;
}

bool download_crew_video(const CrewVideo& v, const std::function<bool()>& cancel,
                         const std::function<void(uint64_t, uint64_t)>& progress, std::string* err) {
  if (crew_cached(v)) return true;
  const fs::path dst = crew_cache_file(v.id);
  std::error_code ec;
  fs::create_directories(dst.parent_path(), ec);
  const auto space = fs::space(dst.parent_path(), ec);
  if (!ec && (int64_t)space.available < v.bytes + (200LL << 20)) {
    if (err) *err = "there isn't enough space on this PC";
    return false;
  }
  ServerApi api;
  if (!open_api(api, err)) return false;
  return api.download("/api/uploads/" + v.id + "/media", v.bytes, dst, cancel, progress, err);
}

bool ask_for_clip(const ClipAsk& a, std::string* err) {
  ServerApi api;
  if (!open_api(api, err)) return false;
  json b = {{"owner", a.owner}, {"note", a.note}};
  if (a.session_id.empty()) b["kind"] = "any";
  else {
    // About 60 Mbit/s at full quality plus audio: a rough size so the owner knows what they're sending.
    b.update({{"kind", "range"}, {"session_id", a.session_id}, {"game_id", a.game_id}, {"game_name", a.game}, {"match_key", a.match_key},
              {"start_utc", a.start_utc}, {"range_start_ms", a.range_start_ms}, {"range_end_ms", a.range_end_ms},
              {"est_bytes", (a.range_end_ms - a.range_start_ms) * 60'000'000LL / 8 / 1000}});
  }
  auto r = api.call("POST", "/api/requests", b.dump(-1, ' ', false, json::error_handler_t::replace));
  if (r.status == 200 || r.status == 201) return true;
  if (err) *err = reply_error(r);
  return false;
}

// ---------------------------------------------------------------- outbox

namespace {
std::mutex g_outbox_mu;
fs::path outbox_file() { return paths::app_data() / L"crew" / L"outbox.json"; }

std::vector<OutboxItem> read_outbox() {
  std::vector<OutboxItem> out;
  const auto t = read_file(outbox_file());
  const json j = parse_object(t ? *t : "");
  for (auto& x : jlist(j, "items")) {
    OutboxItem i{jstr(x, "key"), jstr(x, "file"), jstr(x, "title"), jstr(x, "session_id"), jstr(x, "game_id"), jstr(x, "game"),
                 jstr(x, "match_key"), jstr(x, "start_utc"), jint(x, "duration_ms"), jint(x, "range_start_ms"), jint(x, "range_end_ms"),
                 jint(x, "request_id"), jstr(x, "upload_id")};
    if (!i.key.empty() && !i.file.empty()) out.push_back(std::move(i));
  }
  return out;
}
void write_outbox(const std::vector<OutboxItem>& items) {
  json list = json::array();
  for (auto& i : items)
    list.push_back({{"key", i.key}, {"file", i.file}, {"title", i.title}, {"session_id", i.session_id}, {"game_id", i.game_id}, {"game", i.game},
                    {"match_key", i.match_key}, {"start_utc", i.start_utc}, {"duration_ms", i.duration_ms}, {"range_start_ms", i.range_start_ms},
                    {"range_end_ms", i.range_end_ms}, {"request_id", i.request_id}, {"upload_id", i.upload_id}});
  std::error_code ec;
  fs::create_directories(outbox_file().parent_path(), ec);
  atomic_write(outbox_file(), json{{"items", list}}.dump(2, ' ', false, json::error_handler_t::replace));
}
}  // namespace

std::vector<OutboxItem> load_outbox() {
  std::lock_guard lk(g_outbox_mu);
  return read_outbox();
}
void add_to_outbox(OutboxItem item) {
  std::lock_guard lk(g_outbox_mu);
  auto items = read_outbox();
  auto it = std::find_if(items.begin(), items.end(), [&](auto& i) { return i.key == item.key; });
  if (it != items.end()) *it = std::move(item);
  else items.push_back(std::move(item));
  write_outbox(items);
}
void drop_from_outbox(const std::string& key) {
  std::lock_guard lk(g_outbox_mu);
  auto items = read_outbox();
  if (std::erase_if(items, [&](auto& i) { return i.key == key; })) write_outbox(items);
}

// ---------------------------------------------------------------- what's on this PC

std::optional<std::pair<fs::path, Session>> find_session(const MatchFolders& folders, const std::string& id) {
  if (id.empty()) return std::nullopt;
  // Session folders carry their id as their name; look inside the rest only if that fails.
  for (auto& f : folders)
    if (auto s = load_session(f / widen(id) / L"session.json"); s && s->id == id) return std::make_pair(f / widen(id), *s);
  for (auto& dir : match_dirs(folders))
    if (auto s = load_session(dir / L"session.json"); s && s->id == id) return std::make_pair(dir, *s);
  return std::nullopt;
}

std::optional<LocalClip> local_clip(const fs::path& dir, const Session& s, const json& clip) {
  const std::string file = jstr(clip, "file");
  LocalClip c;
  c.file = dir / widen(file);
  std::error_code ec;
  if (file.empty() || !fs::exists(c.file, ec)) return std::nullopt;
  c.bytes = (int64_t)fs::file_size(c.file, ec);
  c.title = jstr(clip, "label");
  c.start_ms = jint(clip, "start_ms");
  c.end_ms = jint(clip, "end_ms");
  c.session_id = s.id;
  c.game_id = s.game_id;
  c.game = s.game_name;
  c.match_key = jstr(s.extra, "match_key");
  c.start_utc = s.started_utc;
  return c;
}

OutboxItem to_outbox(const LocalClip& c, int64_t request_id) {
  OutboxItem i;
  // The same clip shared twice is one transfer; answering a request is its own.
  i.key = request_id ? "clip:r" + std::to_string(request_id) : "clip:" + c.session_id + "/" + narrow(c.file.filename().wstring());
  i.file = narrow(c.file.wstring());
  i.title = c.title;
  i.session_id = c.session_id;
  i.game_id = c.game_id;
  i.game = c.game;
  i.match_key = c.match_key;
  i.start_utc = c.start_utc;
  i.duration_ms = c.end_ms - c.start_ms;
  i.range_start_ms = c.start_ms;
  i.range_end_ms = c.end_ms;
  i.request_id = request_id;
  return i;
}

std::vector<LocalClip> local_clips(const MatchFolders& folders, size_t limit) {
  std::vector<LocalClip> out;
  for (auto& dir : match_dirs(folders)) {
    if (out.size() >= limit) break;
    auto s = load_session(dir / L"session.json");
    if (!s) continue;
    const auto& clips = jlist(s->extra, "clips");
    for (auto it = clips.rbegin(); it != clips.rend() && out.size() < limit; ++it) {
      if (auto c = local_clip(dir, *s, *it)) out.push_back(std::move(*c));
    }
  }
  return out;
}

}  // namespace gl
