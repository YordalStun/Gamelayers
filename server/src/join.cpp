// The join door: the only thing a PC without a certificate can reach.
//
//   GET  /join/hello    the server's certificate authority and build. Nothing private:
//                       the app checks the fingerprint in its invite against it before
//                       it sends anything of its own.
//   POST /join/lookup   {code} -> what the code is for
//   POST /join          {code, ...} -> this PC's own certificate, as in a setup file
//
// Wrong codes and passwords count towards the same lockout as wrong sign-ins.
#include "impl.h"
#include "gl/log.h"
#include "gl/version.h"

namespace gl::server {

namespace {
constexpr size_t kMaxJoinBody = 64 * 1024;
constexpr const char* kWrongCode = "that code doesn't work. Check it, or ask for a new one";
constexpr const char* kLocked = "too many wrong tries. Wait 15 minutes and try again";
}  // namespace

void FriendServer::join_routes() {
  auto& http = *impl_->http;
  auto& d = *impl_->db;

  // Runs before any of a request's body is read.
  http.set_pre_routing_handler([this](const httplib::Request& req, httplib::Response& res) {
    using H = httplib::Server::HandlerResponse;
    const bool join = req.path == "/join" || req.path == "/join/lookup" || req.path == "/join/hello";
    if (join) {
      const auto len = req.get_header_value_u64("Content-Length");
      if (req.method == "GET" || (req.method == "POST" && req.has_header("Content-Length") && !req.has_header("Transfer-Encoding") && len <= kMaxJoinBody)) return H::Unhandled;
      res.set_header("Connection", "close");
      error(res, 413, "bad request");
      return H::Handled;
    }
    if (peer_fingerprint(req).empty()) {
      res.set_header("Connection", "close");
      error(res, 401, "this PC isn't part of the crew yet", "no_certificate");
      return H::Handled;
    }
    return H::Unhandled;
  });

  http.Get("/join/hello", [this](const httplib::Request&, httplib::Response& res) {
    reply(res, 200, {{"ca_pem", impl_->ca.cert_pem}, {"server", build_to_json(this_build())}});
  });

  struct Found { std::string kind; int64_t user_id = 0, group_id = 0; std::string group; };
  // What a code opens: a crew's invite, the first owner's setup, or a new PC for someone.
  auto find = [this, &d](const std::string& raw) -> std::optional<Found> {
    const std::string code = tidy_code(raw);
    if (code.empty()) return std::nullopt;
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT id,name FROM groups WHERE invite_code=?");
    g.bind(1, code);
    if (g.step()) return Found{"crew", 0, g.i64(0), g.str(1)};
    Stmt c(d.raw(), "SELECT c.kind,COALESCE(c.user_id,0),COALESCE(g.id,0),COALESCE(g.name,'') FROM codes c LEFT JOIN users u ON u.id=c.user_id "
                    "LEFT JOIN groups g ON g.id=u.group_id WHERE c.code_hash=? AND c.expires_ms>?");
    c.bind(1, crypto::sha256_hex(code)).bind(2, now_ms());
    if (!c.step()) return std::nullopt;
    if (c.str(0) == "setup" && has_owner()) return std::nullopt;
    return Found{c.str(0), c.i64(1), c.i64(2), c.str(3)};
  };
  auto seats_left = [this, &d](int64_t gid) -> int64_t {
    const auto set = settings();
    std::lock_guard lk(d.mutex());
    Stmt n(d.raw(), "SELECT COUNT(*) FROM users WHERE group_id=?");
    n.bind(1, gid);
    n.step();
    const int64_t by_seat = set.max_members - n.i64(0);
    const int64_t room = set.multicam_share() - caps_total();
    // A smaller share than usual is still worth joining for, down to 1 GB.
    const int64_t by_room = room < std::min<int64_t>(GB, set.member_cap) ? 0 : std::max<int64_t>(1, room / std::max<int64_t>(1, set.member_cap));
    return std::max<int64_t>(0, std::min(by_seat, by_room));
  };

  http.Post("/join/lookup", [this, &d, find, seats_left](const httplib::Request& req, httplib::Response& res) {
    const std::string src = "join:" + req.remote_addr;
    if (locked_out(src)) return error(res, 429, kLocked, "locked");
    auto b = body_json(req);
    auto f = b ? find(text(*b, "code", 40)) : std::nullopt;
    if (!f) { note_failure(src); return error(res, 404, kWrongCode, "wrong_code"); }
    json out = {{"kind", f->kind}, {"server", build_to_json(this_build())}};
    std::lock_guard lk(d.mutex());
    if (f->kind == "crew") {
      json names = json::array();
      Stmt s(d.raw(), "SELECT display_name FROM users WHERE group_id=? ORDER BY id");
      s.bind(1, f->group_id);
      while (s.step()) names.push_back(s.str(0));
      out["crew"] = f->group;
      out["members"] = names;
      out["seats_left"] = seats_left(f->group_id);
    } else if (f->kind == "device") {
      Stmt s(d.raw(), "SELECT username,display_name FROM users WHERE id=?");
      s.bind(1, f->user_id);
      if (!s.step()) return error(res, 404, kWrongCode, "wrong_code");
      out["crew"] = f->group;
      out["username"] = s.str(0);
      out["name"] = s.str(1);
    } else {
      Stmt s(d.raw(), "SELECT name FROM groups ORDER BY id LIMIT 1");
      out["crew"] = s.step() ? s.str(0) : "";  // only a server set up on the console has one already
    }
    reply(res, 200, out);
  });

  http.Post("/join", [this, &d, find, seats_left](const httplib::Request& req, httplib::Response& res) {
    const std::string src = "join:" + req.remote_addr;
    if (locked_out(src)) return error(res, 429, kLocked, "locked");
    auto b = body_json(req);
    auto f = b ? find(text(*b, "code", 40)) : std::nullopt;
    if (!f) { note_failure(src); return error(res, 404, kWrongCode, "wrong_code"); }
    const std::string password = text(*b, "password", 1000);
    std::string err;

    if (f->kind == "device") {
      std::string user, hash;
      {
        std::lock_guard lk(d.mutex());
        Stmt s(d.raw(), "SELECT username,pass_hash FROM users WHERE id=?");
        s.bind(1, f->user_id);
        if (!s.step()) return error(res, 404, kWrongCode, "wrong_code");
        user = s.str(0);
        hash = s.str(1);
      }
      if (!crypto::verify_password(password, hash)) { note_failure(src); return error(res, 401, "that password is wrong", "wrong_password"); }
      if (d.run("DELETE FROM codes WHERE code_hash=?", {crypto::sha256_hex(tidy_code(text(*b, "code", 40)))}) == 0)
        return error(res, 404, kWrongCode, "wrong_code");  // used a moment ago
      auto nu = issue_device(user, &err, user);
      if (!nu) return error(res, 500, err);
      clear_failures(src);
      return reply(res, 201, {{"username", user}, {"crew", f->group}, {"setup_file", json::parse(nu->setup_json)}});
    }

    const std::string username = trim(text(*b, "username", 80));
    if (!valid_username(username)) return error(res, 400, "user names are 2 to 32 letters, numbers, dots or dashes, without spaces", "bad_username");
    const std::string shown = text(*b, "display_name", 200);
    const std::string name = tidy_display_name(shown.empty() ? username : shown, &err);
    if (name.empty()) return error(res, 400, err, "bad_name");
    if (password.size() < 8) return error(res, 400, "use a password of at least 8 characters", "short_password");
    const std::string hash = crypto::hash_password(password, opt_.pbkdf2_iterations);  // slow on purpose: outside the lock

    std::string group = f->group;
    const bool owner = f->kind == "setup";
    {
      std::lock_guard lk(d.mutex());
      Stmt u(d.raw(), "SELECT 1 FROM users WHERE username=?");
      u.bind(1, username);
      if (u.step()) return error(res, 409, "someone already uses that user name. Pick another", "username_taken");
      int64_t gid = f->group_id;
      if (owner) {
        if (has_owner()) return error(res, 404, kWrongCode, "wrong_code");
        Stmt g(d.raw(), "SELECT id,name FROM groups ORDER BY id LIMIT 1");
        if (g.step()) { gid = g.i64(0); group = g.str(1); }
        else {
          group = trim(text(*b, "crew_name", 80));
          if (!create_group(group, &err, username)) return error(res, 400, err, "bad_crew_name");
          Stmt n(d.raw(), "SELECT id FROM groups WHERE name=?");
          n.bind(1, group);
          n.step();
          gid = n.i64(0);
        }
      }
      if (seats_left(gid) <= 0) return error(res, 409, "this crew is full. Ask the owner to make room", "crew_full");
      if (name_taken(gid, name, 0)) return error(res, 409, "someone in the crew already uses that name. Pick another", "name_taken");
      const auto set = settings();
      const int64_t cap = std::min(set.member_cap, set.multicam_share() - caps_total());
      d.run("INSERT INTO users(username,display_name,pass_hash,role,is_admin,group_id,weekly_cap_bytes,must_change_password,created_ms) VALUES(?,?,?,?,?,?,?,0,?)",
            {username, name, hash, std::string(owner ? "owner" : "member"), static_cast<int64_t>(owner), gid, cap, now_ms()});
      if (owner) {
        d.run("UPDATE groups SET owner_id=? WHERE id=?", {d.last_id(), gid});
        d.run("DELETE FROM codes WHERE kind='setup'");
      }
    }
    audit(username, owner ? "set up this server as its owner" : "joined " + group + " as " + name);
    auto nu = issue_device(username, &err, username);
    if (!nu) return error(res, 500, err);
    clear_failures(src);
    changed();
    reply(res, 201, {{"username", username}, {"crew", group}, {"owner", owner}, {"setup_file", json::parse(nu->setup_json)}});
  });
}

}  // namespace gl::server
