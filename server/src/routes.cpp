// What a signed-in friend's app can do: who's around, sharing and watching
// videos, and asking each other for clips.
#include "impl.h"
#include <algorithm>
#include <fstream>
#include <map>
#include "gl/log.h"
#include "gl/version.h"

namespace gl::server {

namespace {
// Monday 00:00 UTC of the current week.
int64_t week_start_ms(int64_t t) {
  int64_t day = t / 86400000LL;
  int64_t dow = (day + 3) % 7;  // 1970-01-01 was a Thursday; 0 = Monday
  return (day - dow) * 86400000LL;
}
std::string iso_or_empty(int64_t ms) { return ms > 0 ? utc_iso(ms) : std::string{}; }

// A request refused early still has its body on the way: take it in and drop
// it, so the reply gets through and the connection stays usable.
void drain(const httplib::ContentReader& reader) {
  reader([](const char*, size_t) { return true; });
}
}  // namespace

void FriendServer::routes() {
  auto& http = *impl_->http;
  auto& d = *impl_->db;
  http.set_payload_max_length(static_cast<size_t>(opt_.max_chunk_bytes + 4096));
  http.set_post_routing_handler([](const httplib::Request&, httplib::Response& res) {
    res.set_header("X-GL-Build", std::to_string(this_build().build));
    res.set_header("X-GL-Version", version_full());
  });
  http.set_exception_handler([](const httplib::Request& req, httplib::Response& res, std::exception_ptr ep) {
    std::string what = "unknown";
    try { std::rethrow_exception(ep); } catch (const std::exception& e) { what = e.what(); } catch (...) {}
    log_error("{} {} failed: {}", req.method, req.path, what);
    error(res, 500, "server error");
  });

  http.Get("/api/version", [](const httplib::Request&, httplib::Response& res) {
    reply(res, 200, build_to_json(this_build()));
  });

  http.Post("/api/login", [this, &d](const httplib::Request& req, httplib::Response& res) {
    std::string src = req.remote_addr;
    if (locked_out(src)) return error(res, 429, "too many failed attempts, try again in 15 minutes", "locked");
    auto b = body_json(req);
    std::string fp = peer_fingerprint(req);
    if (!b || fp.empty()) return error(res, 400, "bad request");
    const std::string user = text(*b, "username"), pw = text(*b, "password", 1000), machine = text(*b, "machine_id");
    int64_t uid = 0, expires = 0;
    std::string hash, bound, username;
    bool must_change = false, revoked = false, admin = false;
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT u.id,u.pass_hash,u.must_change_password,dv.revoked,COALESCE(dv.machine_id,''),dv.expires_ms,u.is_admin,u.username "
                      "FROM users u JOIN devices dv ON dv.user_id=u.id WHERE u.username=? AND dv.fingerprint=?");
      s.bind(1, user).bind(2, fp);
      if (s.step()) {
        uid = s.i64(0); hash = s.str(1); must_change = s.i64(2) != 0; revoked = s.i64(3) != 0;
        bound = s.str(4); expires = s.i64(5); admin = s.i64(6) != 0; username = s.str(7);
      }
    }
    if (!uid || !crypto::verify_password(pw, hash)) {
      note_failure(src);
      return error(res, 401, "wrong user name or password, or this certificate belongs to someone else", "wrong_password");
    }
    if (revoked) return error(res, 401, "the owner has blocked this PC", "revoked");
    if (expires < now_ms()) return error(res, 401, "this PC's certificate has expired. Ask the owner for a new-PC code", "expired");
    // The setup file works on one PC: bind the certificate to the first machine that uses it.
    if (!bound.empty() && !machine.empty() && bound != machine) return error(res, 403, "this setup file is already used on another PC", "other_pc");
    if (bound.empty() && !machine.empty()) d.run("UPDATE devices SET machine_id=? WHERE fingerprint=?", {machine, fp});
    clear_failures(src);
    impl_->gate->known(src, now_ms());
    std::string token = crypto::random_token();
    d.run("INSERT INTO tokens(token,user_id,kind,fingerprint,expires_ms) VALUES(?,?,?,?,?)",
          {crypto::sha256_hex(token), uid, std::string("user"), fp, now_ms() + opt_.session_hours * 3600000LL});
    const int client_build = static_cast<int>(whole(*b, "client_build"));
    reply(res, 200, {{"token", token}, {"username", username}, {"must_change_password", must_change}, {"is_admin", admin}, {"server", build_to_json(this_build())},
                     {"build_match", describe_match(compare_builds(client_build, this_build().build), client_build, this_build().build)}});
  });

  http.Post("/api/password", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string src = "password:" + c->username;
    if (locked_out(src)) return error(res, 429, "too many wrong tries, try again in 15 minutes", "locked");
    auto b = body_json(req);
    const std::string old_pw = b ? text(*b, "old_password", 1000) : "", new_pw = b ? text(*b, "new_password", 1000) : "";
    if (new_pw.size() < 8) return error(res, 400, "use at least 8 characters", "short_password");
    std::string hash;
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT pass_hash FROM users WHERE id=?");
      s.bind(1, c->user_id);
      if (s.step()) hash = s.str(0);
    }
    if (!crypto::verify_password(old_pw, hash)) { note_failure(src); return error(res, 401, "current password is wrong", "wrong_password"); }
    clear_failures(src);
    d.run("UPDATE users SET pass_hash=?, must_change_password=0 WHERE id=?", {crypto::hash_password(new_pw, opt_.pbkdf2_iterations), c->user_id});
    // Other PCs signed in with the old password have to use the new one.
    d.run("DELETE FROM tokens WHERE user_id=? AND fingerprint<>?", {c->user_id, c->fingerprint});
    audit(c->username, "changed their password");
    reply(res, 200, {{"ok", true}});
  });

  http.Get("/api/me", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT u.weekly_cap_bytes, COALESCE(g.name,''), COALESCE(g.invite_code,''), u.must_change_password FROM users u LEFT JOIN groups g ON g.id=u.group_id WHERE u.id=?");
    s.bind(1, c->user_id);
    s.step();
    int64_t cap = s.i64(0);
    int64_t used = stored_bytes("lan=0 AND kind='multicam' AND user_id=?", {std::to_string(c->user_id)});
    json pcs = json::array();
    Stmt dv(d.raw(), "SELECT fingerprint,created_ms,expires_ms FROM devices WHERE user_id=? AND revoked=0 ORDER BY created_ms");
    dv.bind(1, c->user_id);
    while (dv.step()) pcs.push_back({{"this_pc", dv.str(0) == c->fingerprint}, {"added_utc", utc_iso(dv.i64(1))}, {"expires_utc", utc_iso(dv.i64(2))}});
    const bool lead = c->role == "owner";
    reply(res, 200, {{"username", c->username}, {"name", c->name}, {"role", c->role}, {"is_admin", c->admin}, {"must_change_password", s.i64(3) != 0}, {"group", s.str(1)},
                     {"invite_code", lead ? s.str(2) : ""}, {"invite", lead && !s.str(2).empty() ? invite_line(s.str(2)) : ""},
                     {"weekly_cap_bytes", cap}, {"used_bytes", used}, {"cap_warning", used * 100 >= cap * 80},
                     {"week_resets_utc", utc_iso(week_start_ms(now_ms()) + 7 * 86400000LL)},
                     {"retention_days", settings().retention_days}, {"pcs", pcs},
                     {"server", build_to_json(this_build())}});
  });

  // The name the crew sees. The sign-in name never changes.
  http.Post("/api/profile", [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    std::string err;
    if (!b || !set_display_name(c->username, text(*b, "name"), &err, c->username)) return error(res, 400, err.empty() ? "bad request" : err);
    reply(res, 200, {{"name", tidy_display_name(text(*b, "name"))}});
  });

  // A one-line code that signs you in on another PC of yours.
  http.Post("/api/new-pc", [this](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::string err;
    auto line = device_line(c->username, &err, c->username);
    if (!line) return error(res, 400, err);
    reply(res, 201, {{"line", *line}, {"hours", 24}});
  });

  http.Post("/api/groups/join", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string src = "join:" + req.remote_addr;
    if (locked_out(src)) return error(res, 429, "too many wrong tries. Wait 15 minutes and try again", "locked");
    auto b = body_json(req);
    const std::string code = b ? tidy_code(text(*b, "invite_code")) : "";
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT id,name FROM groups WHERE invite_code=?");
    g.bind(1, code);
    if (!g.step()) { note_failure(src); return error(res, 404, "that invite code doesn't match a crew", "wrong_code"); }
    if (g.i64(0) != c->group_id) {
      Stmt n(d.raw(), "SELECT COUNT(*) FROM users WHERE group_id=?");
      n.bind(1, g.i64(0));
      n.step();
      if (n.i64(0) >= settings().max_members) return error(res, 409, "this crew is full. Ask the owner to make room", "crew_full");
      if (name_taken(g.i64(0), c->name, c->user_id)) return error(res, 409, "someone in that crew already uses your name. Change it first", "name_taken");
      d.run("UPDATE users SET group_id=?, role='member' WHERE id=?", {g.i64(0), c->user_id});
      audit(c->username, "joined crew " + g.str(1));
      changed();
    }
    reply(res, 200, {{"group", g.str(1)}});
  });

  // ---- who's around. The app reports every 30 seconds and once more when it closes.
  http.Post("/api/presence", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b) return error(res, 400, "bad request");
    std::string state = text(*b, "state");
    if (state.empty()) state = "idle";
    if (state != "idle" && state != "queue" && state != "in_game" && state != "offline") return error(res, 400, "state must be idle, queue, in_game or offline");
    if (c->admin && b->contains("utc_offset_min")) {
      // Quiet hours are on the owner's clock: follow it through summer time.
      const auto off = static_cast<int>(whole(*b, "utc_offset_min"));
      if (off != settings().utc_offset_min) change_settings({{"utc_offset_min", off}}, nullptr, "");
    }
    const bool lan = on_lan(req, *b);
    const auto set = settings();
    // An app that isn't on this network yet, as far as it knows, gets the server's addresses here to try:
    // a firewall may have swallowed its question.
    json hosts = json::array();
    if (set.lan_mode && !lan)
      for (auto& n : local_networks()) if (hosts.size() < 8 && is_private_host(n.ip)) hosts.push_back(n.ip);
    std::lock_guard lk(d.mutex());
    const int64_t now = now_ms();
    const std::string game = text(*b, "game_id", 80);
    Stmt was(d.raw(), "SELECT state,COALESCE(game_id,''),updated_ms,lan FROM presence WHERE user_id=?");
    was.bind(1, c->user_id);
    const bool known = was.step();
    const bool fresh = known && now - was.i64(2) < opt_.presence_fresh_ms;
    const bool same = fresh && was.str(0) == state && was.str(1) == game, moved = known && (was.i64(3) != 0) != lan;
    d.run("INSERT INTO presence(user_id,game_id,game_name,match_key,state,client_build,updated_ms,since_ms,lan,lan_waiting,lan_waiting_bytes) VALUES(?,?,?,?,?,?,?,?,?,?,?) "
          "ON CONFLICT(user_id) DO UPDATE SET game_id=excluded.game_id, game_name=excluded.game_name, match_key=excluded.match_key, "
          "since_ms=CASE WHEN ? THEN since_ms ELSE excluded.since_ms END, state=excluded.state, "
          "client_build=excluded.client_build, updated_ms=excluded.updated_ms, lan=excluded.lan, lan_waiting=excluded.lan_waiting, lan_waiting_bytes=excluded.lan_waiting_bytes",
          {c->user_id, game, text(*b, "game_name", 80), text(*b, "match_key", 1000), state, whole(*b, "client_build"), now, now,
           static_cast<int64_t>(lan), std::max<int64_t>(0, whole(*b, "lan_waiting")), std::max<int64_t>(0, whole(*b, "lan_waiting_bytes")), static_cast<int64_t>(same)});
    if (!lan) impl_->links.erase(c->user_id);
    else if (b->contains("lan_mbps")) {
      const std::string over = text(*b, "lan_over", 10);
      impl_->links[c->user_id] = {over == "wifi" || over == "cable" || over == "same" ? over : "", std::clamp<int64_t>(whole(*b, "lan_mbps"), 0, 100'000)};
    }
    if (!same || moved) changed();
    Stmt w(d.raw(), "SELECT COUNT(*) FROM requests WHERE owner_id=? AND owner_ok=0 AND status IN ('pending','uploading','awaiting_owner')");
    w.bind(1, c->user_id);
    w.step();
    reply(res, 200, {{"ok", true}, {"server_build", this_build().build}, {"waiting", w.i64(0)}, {"rev", impl_->rev.load()},
                     {"lan_mode", set.lan_mode}, {"lan_since_ms", set.lan_mode ? set.lan_since_ms : 0}, {"now_ms", now}, {"lan", lan}, {"lan_hosts", hosts}, {"lan_port", port_}});
  });

  // LAN Mode: how fast is it from a PC to here? The PC times it; what it sends is thrown away.
  http.Put("/api/lan/test", [this](const httplib::Request& req, httplib::Response& res, const httplib::ContentReader& reader) {
    drain(reader);
    if (!auth(req, res, false)) return;
    if (!from_nearby(req) || !settings().lan_mode) return error(res, 409, "LAN Mode is off, or you're not on this network", "lan_off");
    reply(res, 200, {{"ok", true}});
  });

  http.Get("/api/group", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    if (!c->group_id) return error(res, 404, "you're not in a crew yet");
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT name FROM groups WHERE id=?");
    g.bind(1, c->group_id);
    g.step();
    json members = json::array();
    std::map<std::string, json> matches;  // match_key -> usernames
    Stmt s(d.raw(), "SELECT u.username,u.role,COALESCE(p.state,'offline'),COALESCE(p.game_id,''),COALESCE(p.match_key,''),COALESCE(p.updated_ms,0),COALESCE(p.client_build,0),"
                    "u.display_name,COALESCE(p.game_name,''),COALESCE(p.since_ms,0),COALESCE(p.lan,0) "
                    "FROM users u LEFT JOIN presence p ON p.user_id=u.id WHERE u.group_id=? ORDER BY u.display_name COLLATE NOCASE");
    s.bind(1, c->group_id);
    int64_t now = now_ms();
    while (s.step()) {
      const bool fresh = now - s.i64(5) < opt_.presence_fresh_ms;
      const std::string state = fresh ? s.str(2) : "offline";
      const bool here = state != "offline";
      members.push_back({{"username", s.str(0)}, {"name", s.str(7)}, {"role", s.str(1)}, {"state", state}, {"game_id", here ? s.str(3) : ""}, {"game", here ? s.str(8) : ""},
                         {"since_utc", here ? iso_or_empty(s.i64(9)) : ""}, {"last_seen_utc", iso_or_empty(s.i64(5))},
                         {"client_build", s.i64(6)}, {"build_matches", s.i64(6) == this_build().build}, {"lan", here && s.i64(10) != 0}});
      if (state == "in_game" && !s.str(4).empty()) {
        auto& m = matches[s.str(4)];
        if (m.is_null()) m = {{"match_key", s.str(4)}, {"game_id", s.str(3)}, {"game", s.str(8)}, {"members", json::array()}};
        m["members"].push_back(s.str(0));
      }
    }
    json multicam = json::array();
    for (auto& [k, m] : matches) if (m["members"].size() >= 2) multicam.push_back(m);
    reply(res, 200, {{"group", g.str(0)}, {"members", members}, {"multicam_live", multicam}, {"rev", impl_->rev.load()}});
  });

  // ---- uploads: multi-cam copies (720p, after each game), full-quality ranges
  // a friend asked for, and clips someone chose to share.
  http.Post("/api/uploads", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b || !c->group_id) return error(res, 400, "bad request or not in a crew");
    std::string kind = text(*b, "kind");
    if (kind.empty()) kind = "multicam";
    const int64_t bytes = whole(*b, "bytes");
    // "game" is the original recording as it is. Only LAN Mode takes those.
    if ((kind != "multicam" && kind != "full" && kind != "clip" && kind != "game") || bytes <= 0) return error(res, 400, "kind must be multicam, full, clip or game, with a size");
    const bool lan = on_lan(req, *b);
    if (kind == "game" && !lan) return error(res, 409, "original recordings are only taken in LAN Mode, from PCs on the server's own network", "lan_off");
    const std::string session_id = text(*b, "session_id", 200);
    if (session_id.empty()) return error(res, 400, "session_id is required");
    const auto set = settings();
    const int64_t request_id = whole(*b, "request_id");
    std::lock_guard lk(d.mutex());
    if (lan && !request_id) {
      // The same file again (the app lost track of it): carry on with what's here.
      Stmt u(d.raw(), "SELECT id,bytes_received,status FROM uploads WHERE user_id=? AND session_id=? AND kind=? AND range_start_ms=? AND bytes_expected=? AND lan=1 AND status IN ('uploading','ready')");
      u.bind(1, c->user_id).bind(2, session_id).bind(3, kind).bind(4, whole(*b, "range_start_ms")).bind(5, bytes);
      if (u.step()) return reply(res, 200, {{"id", u.str(0)}, {"offset", u.i64(1)}, {"status", u.str(2)}, {"chunk_bytes", opt_.max_chunk_bytes}, {"lan", true}});
    }
    if (kind == "multicam" && !lan) {
      Stmt cap(d.raw(), "SELECT weekly_cap_bytes FROM users WHERE id=?");
      cap.bind(1, c->user_id);
      cap.step();
      int64_t limit = cap.i64(0);
      if (bytes > limit) return error(res, 413, "this copy is bigger than your whole weekly share", "too_big");
      const bool auto_free = yes(*b, "free_oldest", true);
      while (stored_bytes("lan=0 AND kind='multicam' AND user_id=?", {std::to_string(c->user_id)}) + bytes > limit) {
        if (!auto_free) return reply(res, 409, {{"error", "your weekly share is used up"}, {"cap_bytes", limit}});
        Stmt o(d.raw(), "SELECT id FROM uploads WHERE user_id=? AND lan=0 AND kind='multicam' AND status<>'deleted' ORDER BY created_ms LIMIT 1");
        o.bind(1, c->user_id);
        if (!o.step()) break;
        delete_upload(o.str(0), "weekly cap: oldest removed");
      }
    } else if (kind == "full" || kind == "clip") {
      if (!lan && bytes > set.full_reserve) return error(res, 413, "this clip is bigger than all the space the server keeps for clips", "too_big");
      if (kind == "full" || request_id) {
        Stmt r(d.raw(), "SELECT owner_id,status,COALESCE(upload_id,'') FROM requests WHERE id=?");
        r.bind(1, request_id);
        if (!r.step() || r.i64(0) != c->user_id) return error(res, 403, "full-quality uploads answer a request made to you");
        const std::string st = r.str(1), prev = r.str(2);
        if (st == "uploading" && !prev.empty()) {
          // Started before (the app was closed half-way): carry on with that one if it's the same file.
          Stmt u(d.raw(), "SELECT bytes_received FROM uploads WHERE id=? AND bytes_expected=? AND status='uploading'");
          u.bind(1, prev).bind(2, bytes);
          if (u.step()) return reply(res, 200, {{"id", prev}, {"offset", u.i64(0)}, {"chunk_bytes", opt_.max_chunk_bytes}});
          delete_upload(prev, "sent again");
        } else if (st != "pending") return error(res, 409, "that request is already " + st, "not_pending");
      }
    }
    std::string id = crypto::random_token(12);
    json tracks = b->contains("tracks") && (*b)["tracks"].is_array() ? (*b)["tracks"] : json::array();
    d.run("INSERT INTO uploads(id,user_id,group_id,session_id,game_id,game_name,match_key,kind,title,request_id,start_utc,duration_ms,"
          "range_start_ms,range_end_ms,tracks,bytes_expected,created_ms,lan) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
          {id, c->user_id, c->group_id, session_id, text(*b, "game_id", 80), text(*b, "game_name", 80), text(*b, "match_key", 1000), kind, text(*b, "title", 120), request_id,
           text(*b, "start_utc", 40), whole(*b, "duration_ms"), whole(*b, "range_start_ms"), whole(*b, "range_end_ms"),
           tracks.dump(-1, ' ', false, json::error_handler_t::replace), bytes, now_ms(), static_cast<int64_t>(lan)});
    if (request_id && kind != "multicam") {
      d.run("UPDATE requests SET status='uploading', upload_id=?, updated_ms=? WHERE id=?", {id, now_ms(), request_id});
      changed();
    }
    std::ofstream(media_path(id), std::ios::binary | std::ios::trunc);
    reply(res, 201, {{"id", id}, {"offset", 0}, {"status", "uploading"}, {"chunk_bytes", opt_.max_chunk_bytes}, {"lan", lan}});
  });

  http.Get(R"(/api/uploads/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT bytes_received,bytes_expected,status FROM uploads WHERE id=? AND user_id=? AND status<>'deleted'");
    s.bind(1, std::string(req.matches[1])).bind(2, c->user_id);
    if (!s.step()) return error(res, 404, "no such upload");
    reply(res, 200, {{"offset", s.i64(0)}, {"bytes", s.i64(1)}, {"status", s.str(2)}});
  });

  // Take back something you shared.
  http.Delete(R"(/api/uploads/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string id = req.matches[1];
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT lan,status FROM uploads WHERE id=? AND user_id=? AND status<>'deleted'");
      s.bind(1, id).bind(2, c->user_id);
      if (!s.step()) return error(res, 404, "no such upload");
      if (s.i64(0) && s.str(1) == "ready" && !c->admin) return error(res, 403, "this video was stored in LAN Mode: only the server's owner can delete it", "lan_kept");
    }
    delete_upload(id, "taken back by " + c->username);
    reply(res, 200, {{"ok", true}});
  });

  // The next part of a file, written to disk as it arrives. Whatever made it
  // before a dropped connection counts: the app asks where to go on from.
  http.Put(R"(/api/uploads/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res, const httplib::ContentReader& reader) {
    auto c = auth(req, res, false);
    if (!c) return drain(reader);
    const std::string id = req.matches[1];
    int64_t offset = -1;
    try { offset = std::stoll(req.get_param_value("offset")); } catch (...) {}
    struct Busy {
      Impl& im; std::string id; bool mine = false;
      Busy(Impl& i, std::string x) : im(i), id(std::move(x)) { std::lock_guard lk(im.busy_mu); mine = im.busy.insert(id).second; }
      ~Busy() { if (mine) { std::lock_guard lk(im.busy_mu); im.busy.erase(id); } }
    } busy(*impl_, id);
    int64_t got = 0, want = 0, request_id = 0;
    bool lan = false;
    std::string kind, what;
    {
      std::unique_lock lk(d.mutex());
      Stmt s(d.raw(), "SELECT bytes_received,bytes_expected,status,kind,COALESCE(request_id,0),game_name,title,lan FROM uploads WHERE id=? AND user_id=? AND status<>'deleted'");
      s.bind(1, id).bind(2, c->user_id);
      if (!s.step()) { lk.unlock(); drain(reader); return error(res, 404, "no such upload"); }
      got = s.i64(0); want = s.i64(1); kind = s.str(3); request_id = s.i64(4); lan = s.i64(7) != 0;
      what = s.str(6).empty() ? s.str(5) : s.str(6);
      const std::string status = s.str(2);
      // Resumable: the client sends the offset it thinks it is at; a mismatch tells it where to resume.
      if (status != "uploading" || offset != got || !busy.mine) {
        lk.unlock();
        drain(reader);
        if (status != "uploading") return reply(res, 409, {{"error", "upload is " + status}, {"offset", got}, {"status", status}});
        if (!busy.mine) return error(res, 423, "this file is already being sent from somewhere else", "busy");
        return reply(res, 409, {{"error", "offset mismatch"}, {"offset", got}});
      }
    }
    const auto len = static_cast<int64_t>(req.get_header_value_u64("Content-Length"));
    if (len <= 0 || got + len > want) { drain(reader); return error(res, 400, "chunk is empty or runs past the declared size"); }
    const int64_t cap = settings().media_cap;
    // LAN Mode has no limit but the disk itself; it leaves a little more room for Windows.
    auto no_room = [&] {
      std::error_code ec;
      const auto space = fs::space(opt_.data_dir, ec);
      if (!ec && static_cast<int64_t>(space.available) < len + (lan ? opt_.lan_keep_free : 200 * 1024 * 1024)) return true;
      return !lan && stored_bytes("lan=0") + len > cap;
    };
    if (no_room()) {
      maintenance();
      if (no_room()) {
        drain(reader);
        return error(res, 507, "the server is out of space", "full");
      }
    }
    std::fstream f(media_path(id), std::ios::binary | std::ios::in | std::ios::out);
    if (!f) { drain(reader); return error(res, 500, "cannot open media file"); }
    f.seekp(got);
    const int64_t end = got + len;
    impl_->transfers.note(Transfers::In, id, c->name, what, 0, got, want);
    const bool whole_part = reader([&](const char* p, size_t n) {
      while (n) {
        const size_t part = lan ? std::min<size_t>(n, 256 * 1024) : std::min(n, impl_->in.block(256 * 1024));
        if (got + static_cast<int64_t>(part) > end || !running_) return false;
        if (!lan) impl_->in.take(part, running_);
        f.write(p, static_cast<std::streamsize>(part));
        if (!f) return false;
        got += static_cast<int64_t>(part);
        p += part;
        n -= part;
        impl_->transfers.note(Transfers::In, id, c->name, what, static_cast<int64_t>(part), got, want);
      }
      return true;
    });
    f.close();
    const bool written = !f.fail();
    if (!written) return error(res, 500, "write failed");
    std::string status = "uploading";
    {
      std::lock_guard lk(d.mutex());
      if (got == want) {
        status = "ready";
        if (kind != "multicam" && request_id) {
          Stmt r(d.raw(), "SELECT owner_ok,kind FROM requests WHERE id=?");
          r.bind(1, request_id);
          const bool found = r.step();
          // A clip its owner picked by hand, or said yes to already, goes straight out.
          const bool ok = found && (r.i64(0) || kind == "clip");
          if (!ok) status = "awaiting_owner";
          if (found) d.run("UPDATE requests SET status=?, owner_ok=?, updated_ms=? WHERE id=?", {std::string(ok ? "approved" : "awaiting_owner"), static_cast<int64_t>(ok), now_ms(), request_id});
        }
      }
      d.run("UPDATE uploads SET bytes_received=?, status=? WHERE id=? AND status='uploading'", {got, status, id});
    }
    if (got == want) {
      impl_->transfers.finished(Transfers::In, id, c->name);
      changed();
      if (impl_->encoder) impl_->encoder->wake();
    }
    if (!whole_part) return error(res, 400, "the connection dropped part-way");
    reply(res, 200, {{"offset", got}, {"status", status}});
  });

  http.Get(R"(/api/uploads/([0-9a-f]+)/media)", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string id = req.matches[1];
    auto file = std::make_shared<std::ifstream>();
    int64_t size = 0;
    std::string what;
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT up.group_id,up.status,up.user_id,up.bytes_received,up.game_name,up.title,u.display_name FROM uploads up JOIN users u ON u.id=up.user_id WHERE up.id=?");
      s.bind(1, id);
      if (!s.step() || s.i64(0) != c->group_id || s.str(1) == "deleted") return error(res, 404, "that video is no longer on the server", "gone");
      const bool own = s.i64(2) == c->user_id;
      // Downloads need owner consent: full-quality copies only once the owner approved.
      if (s.str(1) != "ready" && !(own && s.str(1) == "awaiting_owner")) return error(res, 409, "not available yet: " + s.str(1));
      size = s.i64(3);
      what = s.str(6) + (s.str(5).empty() && s.str(4).empty() ? "" : " \u00b7 " + (s.str(5).empty() ? s.str(4) : s.str(5)));
      // The app says how big the file was when it started. If the quiet hours have
      // made it smaller since, the second half of the new file wouldn't fit the first half of the old.
      if (req.has_param("bytes") && req.get_param_value("bytes") != std::to_string(size)) return error(res, 412, "this video has changed on the server", "changed");
      file->open(media_path(id), std::ios::binary);  // under the lock, so size and file belong together
    }
    if (!*file) return error(res, 404, "that video is no longer on the server", "gone");
    impl_->transfers.note(Transfers::Out, id, c->name, what, 0, 0, size);
    const bool lan = from_nearby(req) && settings().lan_mode;  // no speed limit inside the house
    res.set_content_provider(
        static_cast<size_t>(size), "video/mp4",
        [this, file, id, who = c->name, what, size, lan, buf = std::make_shared<std::string>()](size_t offset, size_t length, httplib::DataSink& sink) {
          const size_t n = lan ? std::min<size_t>(length, 256 * 1024) : std::min(length, impl_->out.block(256 * 1024));
          if (!lan) impl_->out.take(n, running_);
          if (!running_) return false;
          buf->resize(n);
          file->clear();
          file->seekg(static_cast<std::streamoff>(offset));
          file->read(buf->data(), static_cast<std::streamsize>(n));
          const auto got = file->gcount();
          if (got <= 0 || !sink.write(buf->data(), static_cast<size_t>(got))) return false;
          impl_->transfers.note(Transfers::Out, id, who, what, got, static_cast<int64_t>(offset) + got, size);
          return true;
        },
        [this, id, who = c->name](bool) { impl_->transfers.finished(Transfers::Out, id, who); });
  });

  // Everything the crew has shared.
  http.Get("/api/multicam", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::string key = req.get_param_value("match_key");
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT up.id,u.username,up.session_id,up.game_id,up.match_key,up.start_utc,up.duration_ms,up.tracks,up.bytes_received,up.kind,up.range_start_ms,up.range_end_ms,"
                    "u.display_name,up.game_name,up.title,up.created_ms,up.encode_state,COALESCE(up.request_id,0),up.lan,up.from_name "
                    "FROM uploads up JOIN users u ON u.id=up.user_id WHERE up.group_id=? AND up.status='ready' AND (?='' OR up.match_key=?) ORDER BY up.created_ms DESC LIMIT 1000");
    s.bind(1, c->group_id).bind(2, key).bind(3, key);
    json out = json::array();
    const int64_t keep = settings().retention_days * 86400000LL;
    while (s.step()) {
      json tracks = json::parse(s.str(7), nullptr, false);
      if (tracks.is_discarded()) tracks = json::array();
      const bool lan = s.i64(18) != 0, left = !s.str(19).empty();  // left: by someone who's no longer in the crew
      out.push_back({{"id", s.str(0)}, {"owner", left ? "" : s.str(1)}, {"owner_name", left ? s.str(19) : s.str(12)}, {"lan", lan}, {"session_id", s.str(2)}, {"game_id", s.str(3)}, {"game", s.str(13)}, {"match_key", s.str(4)},
                     {"start_utc", s.str(5)}, {"duration_ms", s.i64(6)}, {"tracks", tracks}, {"bytes", s.i64(8)},
                     {"kind", s.str(9)}, {"title", s.str(14)}, {"range_start_ms", s.i64(10)}, {"range_end_ms", s.i64(11)}, {"request_id", s.i64(17)},
                     {"shared_utc", utc_iso(s.i64(15))}, {"until_utc", lan ? "" : utc_iso(s.i64(15) + keep)}, {"smaller", s.str(16) == "done"}});
    }
    reply(res, 200, {{"videos", out}, {"rev", impl_->rev.load()}});
  });

  // ---- who played which match, with their score and moments: the crew panel next to a video and
  // the marks on its timeline. Sent after every shared game, also when its video isn't (yet).
  http.Post("/api/played", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    const std::string session = b ? text(*b, "session_id", 200) : "";
    if (session.empty() || !c->group_id) return error(res, 400, "bad request or not in a crew");
    auto part = [&](const char* k, bool list) {
      auto it = b->find(k);
      if (it == b->end() || !(list ? it->is_array() : it->is_object())) return std::string(list ? "[]" : "{}");
      return it->dump(-1, ' ', false, json::error_handler_t::replace);
    };
    const std::string score = part("score", false), moments = part("moments", true);
    if (score.size() > 4096 || moments.size() > 128 * 1024) return error(res, 413, "too many moments", "too_big");
    d.run("INSERT INTO played(user_id,group_id,session_id,game_id,game_name,match_key,start_ms,duration_ms,score,moments,zero_ms,created_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?,?) "
          "ON CONFLICT(user_id,session_id) DO UPDATE SET group_id=excluded.group_id,game_id=excluded.game_id,game_name=excluded.game_name,match_key=excluded.match_key,"
          "start_ms=excluded.start_ms,duration_ms=excluded.duration_ms,score=excluded.score,moments=excluded.moments,zero_ms=excluded.zero_ms",
          {c->user_id, c->group_id, session, text(*b, "game_id", 80), text(*b, "game_name", 80), text(*b, "match_key", 1000), whole(*b, "start_ms"), whole(*b, "duration_ms"), score, moments,
           b->contains("zero_ms") && (*b)["zero_ms"].is_number() ? std::to_string(whole(*b, "zero_ms")) : std::string(), now_ms()});
    // Some games only say afterwards which match it was, when the video is here already.
    if (const std::string key = text(*b, "match_key", 1000); !key.empty()) d.run("UPDATE uploads SET match_key=? WHERE user_id=? AND session_id=? AND COALESCE(match_key,'')=''", {key, c->user_id, session});
    changed();
    reply(res, 200, {{"ok", true}});
  });
  // Everyone's matches that started between `from` and `to` (Unix time in ms).
  http.Get("/api/played", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    int64_t from = 0, to = 0;
    try { from = std::stoll(req.get_param_value("from")); to = std::stoll(req.get_param_value("to")); } catch (...) { return error(res, 400, "from and to are needed"); }
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT u.username,u.display_name,p.session_id,p.game_id,p.game_name,p.match_key,p.start_ms,p.duration_ms,p.score,p.moments,p.zero_ms "
                    "FROM played p JOIN users u ON u.id=p.user_id WHERE p.group_id=? AND p.start_ms>=? AND p.start_ms<=? ORDER BY p.start_ms LIMIT 200");
    s.bind(1, c->group_id).bind(2, from).bind(3, to);
    json out = json::array();
    auto read = [](const std::string& t, json none) {
      auto j = json::parse(t, nullptr, false);
      return j.is_discarded() ? none : j;
    };
    while (s.step()) {
      out.push_back({{"owner", s.str(0)}, {"owner_name", s.str(1)}, {"session_id", s.str(2)}, {"game_id", s.str(3)}, {"game", s.str(4)}, {"match_key", s.str(5)},
                     {"start_ms", s.i64(6)}, {"duration_ms", s.i64(7)}, {"score", read(s.str(8), json::object())}, {"moments", read(s.str(9), json::array())}});
      if (const auto z = s.str(10); !z.empty()) out.back()["zero_ms"] = std::stoll(z);
    }
    reply(res, 200, {{"played", out}});
  });

  // ---- asking a friend for a clip. Two kinds: a stretch of a game they shared,
  // in full quality, or just a note ("that ace yesterday") that they answer with a clip.
  // Visible to the whole crew.
  http.Post("/api/requests", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b) return error(res, 400, "bad request");
    std::string note = trim(text(*b, "note", 300));
    std::replace_if(note.begin(), note.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x20; }, ' ');
    const bool any = text(*b, "kind") == "any";
    const int64_t a = any ? 0 : whole(*b, "range_start_ms", -1), z = any ? 0 : whole(*b, "range_end_ms", -1);
    if (any && note.empty()) return error(res, 400, "say which moment you'd like");
    if (!any && (a < 0 || z <= a || z - a > 4 * 60 * 60 * 1000)) return error(res, 400, "pick a range of up to 4 hours");
    std::lock_guard lk(d.mutex());
    Stmt o(d.raw(), "SELECT id FROM users WHERE username=? AND group_id=?");
    o.bind(1, text(*b, "owner")).bind(2, c->group_id);
    if (!o.step()) return error(res, 404, "that friend isn't in your crew");
    if (o.i64(0) == c->user_id) return error(res, 400, "that's your own footage");
    const std::string session = text(*b, "session_id", 200);
    if (!any) {
      // Asked twice (a double click, or both of you): one is enough.
      Stmt dup(d.raw(), "SELECT id,status FROM requests WHERE requester_id=? AND owner_id=? AND session_id=? AND range_start_ms=? AND range_end_ms=? AND status IN ('pending','uploading','awaiting_owner')");
      dup.bind(1, c->user_id).bind(2, o.i64(0)).bind(3, session).bind(4, a).bind(5, z);
      if (dup.step()) return reply(res, 200, {{"id", dup.i64(0)}, {"status", dup.str(1)}});
    }
    Stmt open(d.raw(), "SELECT COUNT(*) FROM requests WHERE requester_id=? AND status IN ('pending','uploading','awaiting_owner')");
    open.bind(1, c->user_id);
    open.step();
    if (open.i64(0) >= 20) return error(res, 409, "you already have 20 requests open. Wait for some to be answered", "too_many");
    d.run("INSERT INTO requests(group_id,requester_id,owner_id,kind,note,session_id,game_id,game_name,match_key,start_utc,range_start_ms,range_end_ms,est_bytes,created_ms,updated_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
          {c->group_id, c->user_id, o.i64(0), std::string(any ? "any" : "range"), note, session, text(*b, "game_id", 80), text(*b, "game_name", 80), text(*b, "match_key", 1000),
           text(*b, "start_utc", 40), a, z, whole(*b, "est_bytes"), now_ms(), now_ms()});
    int64_t rid = d.last_id();
    audit(c->username, std::format("asked {} for a clip (#{})", text(*b, "owner"), rid));
    changed();
    reply(res, 201, {{"id", rid}, {"status", "pending"}});
  });

  http.Get("/api/requests", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT r.id,rq.username,ow.username,r.session_id,r.match_key,r.range_start_ms,r.range_end_ms,r.est_bytes,r.status,COALESCE(r.upload_id,''),r.created_ms,"
                    "rq.display_name,ow.display_name,r.kind,r.note,r.owner_ok,r.game_id,r.game_name,r.start_utc,COALESCE(up.bytes_received,0),COALESCE(up.bytes_expected,0),r.updated_ms "
                    "FROM requests r JOIN users rq ON rq.id=r.requester_id JOIN users ow ON ow.id=r.owner_id LEFT JOIN uploads up ON up.id=r.upload_id "
                    "WHERE r.group_id=? ORDER BY r.created_ms DESC LIMIT 100");
    s.bind(1, c->group_id);
    json out = json::array();
    while (s.step())
      out.push_back({{"id", s.i64(0)}, {"requester", s.str(1)}, {"requester_name", s.str(11)}, {"owner", s.str(2)}, {"owner_name", s.str(12)}, {"session_id", s.str(3)}, {"match_key", s.str(4)},
                     {"kind", s.str(13)}, {"note", s.str(14)}, {"owner_ok", s.i64(15) != 0}, {"game_id", s.str(16)}, {"game", s.str(17)}, {"start_utc", s.str(18)},
                     {"range_start_ms", s.i64(5)}, {"range_end_ms", s.i64(6)}, {"est_bytes", s.i64(7)}, {"status", s.str(8)},
                     {"upload_id", s.str(9)}, {"sent_bytes", s.i64(19)}, {"bytes", s.i64(20)}, {"created_utc", utc_iso(s.i64(10))}, {"updated_utc", iso_or_empty(s.i64(21))},
                     {"for_me", s.str(2) == c->username}, {"mine", s.str(1) == c->username}});
    reply(res, 200, {{"requests", out}, {"rev", impl_->rev.load()}});
  });

  struct Ask { std::string status, upload, kind; };
  // One request, if this person is the one who may act on it.
  auto load = [&d](const std::string& id_text, int64_t user, bool as_owner) -> std::optional<Ask> {
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), std::string("SELECT status,COALESCE(upload_id,''),kind FROM requests WHERE id=? AND ") + (as_owner ? "owner_id" : "requester_id") + "=?");
    s.bind(1, id_text).bind(2, user);
    if (!s.step()) return std::nullopt;
    return Ask{s.str(0), s.str(1), s.str(2)};
  };
  auto open_status = [](const std::string& s) { return s == "pending" || s == "uploading" || s == "awaiting_owner"; };

  // The owner's answer. Yes may come before the clip has finished uploading: it goes out as soon as it has.
  http.Post(R"(/api/requests/(\d{1,15})/decision)", [this, &d, load, open_status](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b || !b->contains("approve")) return error(res, 400, "send {\"approve\": true|false}");
    const bool approve = yes(*b, "approve");
    const std::string id = req.matches[1];
    std::string status;
    {
      std::lock_guard lk(d.mutex());
      auto r = load(id, c->user_id, true);
      if (!r) return error(res, 404, "no such request for you");
      if (!open_status(r->status)) return error(res, 409, "already " + r->status, "not_pending");
      if (approve) {
        status = r->status == "awaiting_owner" ? "approved" : r->status;
        d.run("UPDATE requests SET owner_ok=1, status=?, updated_ms=? WHERE id=?", {status, now_ms(), id});
        if (status == "approved") d.run("UPDATE uploads SET status='ready' WHERE id=? AND status='awaiting_owner'", {r->upload});
      } else {
        status = "declined";
        d.run("UPDATE requests SET status='declined', owner_ok=0, updated_ms=? WHERE id=?", {now_ms(), id});
        if (!r->upload.empty()) delete_upload(r->upload, "owner declined");  // the server deletes whatever was uploaded
      }
    }
    audit(c->username, std::format("said {} to clip request #{}", approve ? "yes" : "no", id));
    changed();
    reply(res, 200, {{"status", status}});
  });

  // The asker changed their mind.
  http.Post(R"(/api/requests/(\d{1,15})/cancel)", [this, &d, load, open_status](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string id = req.matches[1];
    std::lock_guard lk(d.mutex());
    auto r = load(id, c->user_id, false);
    if (!r) return error(res, 404, "no such request of yours");
    if (!open_status(r->status)) return error(res, 409, "already " + r->status, "not_pending");
    d.run("UPDATE requests SET status='cancelled', updated_ms=? WHERE id=?", {now_ms(), id});
    if (!r->upload.empty()) delete_upload(r->upload, "request cancelled");
    changed();
    reply(res, 200, {{"status", "cancelled"}});
  });

  // The owner's app looked and the recording isn't there any more.
  http.Post(R"(/api/requests/(\d{1,15})/unavailable)", [this, &d, load](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    const std::string id = req.matches[1];
    std::lock_guard lk(d.mutex());
    auto r = load(id, c->user_id, true);
    if (!r) return error(res, 404, "no such request for you");
    if (r->status != "pending") return error(res, 409, "already " + r->status, "not_pending");
    d.run("UPDATE requests SET status='unavailable', updated_ms=? WHERE id=?", {now_ms(), id});
    changed();
    reply(res, 200, {{"status", "unavailable"}});
  });
}

}  // namespace gl::server
