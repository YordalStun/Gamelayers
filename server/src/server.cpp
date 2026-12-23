#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include "server.h"
#include <httplib/httplib.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include "db.h"
#include "gl/log.h"
#include "gl/version.h"

namespace gl::server {
using nlohmann::json;
using db::Stmt;

namespace {
constexpr const char* kCodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // no 0/O/1/I
constexpr int64_t kPresenceFreshMs = 3 * 60 * 1000;

int64_t now_ms() { return unix_ms(); }

void reply(httplib::Response& res, int status, const json& body) {
  res.status = status;
  res.set_content(body.dump(), "application/json");
}
void error(httplib::Response& res, int status, const std::string& msg) { reply(res, status, {{"error", msg}}); }

std::optional<json> body_json(const httplib::Request& req) {
  try { return json::parse(req.body); } catch (...) { return std::nullopt; }
}

// Monday 00:00 UTC of the current week.
int64_t week_start_ms(int64_t t) {
  int64_t day = t / 86400000LL;
  int64_t dow = (day + 3) % 7;  // 1970-01-01 was a Thursday; 0 = Monday
  return (day - dow) * 86400000LL;
}

bool valid_username(const std::string& u) {
  if (u.size() < 2 || u.size() > 32) return false;
  return std::all_of(u.begin(), u.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'; });
}
}  // namespace

struct FriendServer::Caller {
  int64_t user_id = 0;
  std::string username;
  std::string role;
  int64_t group_id = 0;
  std::string fingerprint;
  bool admin = false;
};

struct FriendServer::Impl {
  std::unique_ptr<db::Db> db;
  std::unique_ptr<httplib::SSLServer> http;
  crypto::KeyCert ca;
  std::string server_url;
  std::mutex maint_mu;
  std::condition_variable maint_cv;
};

FriendServer::FriendServer(Options o) : opt_(std::move(o)), impl_(std::make_unique<Impl>()) {}
FriendServer::~FriendServer() { stop(); }

std::optional<InitResult> FriendServer::init(const fs::path& dir, const std::vector<std::string>& hosts, int port,
                                             std::string* err) {
  std::error_code ec;
  fs::create_directories(dir / "media", ec);
  if (fs::exists(dir / "ca.pem")) { if (err) *err = "already set up: " + (dir / "ca.pem").string(); return std::nullopt; }
  auto ca = crypto::make_ca("Lobby Tapes server CA", 3650);
  if (!ca) { if (err) *err = "could not create the certificate authority"; return std::nullopt; }
  std::vector<std::string> h = hosts.empty() ? std::vector<std::string>{"localhost", "127.0.0.1"} : hosts;
  auto srv = crypto::make_server_cert(*ca, h, 825);
  auto admin = crypto::make_client_cert(*ca, "admin", "admin", 730);  // decided: 2-year admin certificate
  if (!srv || !admin) { if (err) *err = "could not create certificates"; return std::nullopt; }
  bool ok = atomic_write(dir / "ca.key", ca->key_pem) && atomic_write(dir / "ca.pem", ca->cert_pem) &&
            atomic_write(dir / "server.key", srv->key_pem) && atomic_write(dir / "server.pem", srv->cert_pem);
#ifndef _WIN32
  fs::permissions(dir / "ca.key", fs::perms::owner_read | fs::perms::owner_write, ec);
  fs::permissions(dir / "server.key", fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
  InitResult r;
  r.server_url = std::format("https://{}:{}", h[0], port);
  std::string pw = crypto::random_code(16, kCodeAlphabet);
  auto p12 = crypto::make_pkcs12(*admin, ca->cert_pem, "Lobby Tapes admin", pw);
  if (!p12) { if (err) *err = "could not bundle the admin certificate"; return std::nullopt; }
  json setup = {{"type", "gamelayers-setup"}, {"schema", 1}, {"role", "admin"}, {"username", "admin"},
                {"server_url", r.server_url}, {"ca_pem", ca->cert_pem}, {"p12_base64", crypto::base64(*p12)},
                {"p12_password", pw}, {"server_build", this_build().build},
                {"cert_pem", admin->cert_pem}, {"key_pem", admin->key_pem}};
  r.admin_setup_file = dir / "admin.gl-cert";
  ok = ok && atomic_write(r.admin_setup_file, setup.dump(2)) && atomic_write(dir / "server_url.txt", r.server_url);
  if (!ok) { if (err) *err = "could not write files in " + dir.string(); return std::nullopt; }
  db::Db d((dir / "gamelayers.db").string());
  db::migrate(d);
  d.set_setting("server_url", r.server_url);
  d.set_setting("admin_cert_fp", crypto::cert_fingerprint_pem(admin->cert_pem));
  return r;
}

bool FriendServer::open(std::string* err) {
  try {
    auto key = read_file(opt_.data_dir / "ca.key");
    auto pem = read_file(opt_.data_dir / "ca.pem");
    if (!key || !pem) { if (err) *err = "not set up yet: run with --init first"; return false; }
    impl_->ca = {*key, *pem};
    std::error_code ec;
    fs::create_directories(opt_.data_dir / "media", ec);
    impl_->db = std::make_unique<db::Db>((opt_.data_dir / "gamelayers.db").string());
    db::migrate(*impl_->db);
    impl_->server_url = impl_->db->get_setting("server_url").value_or("");
    return true;
  } catch (const std::exception& e) {
    if (err) *err = e.what();
    return false;
  }
}

void FriendServer::audit(const std::string& who, const std::string& what) {
  impl_->db->run("INSERT INTO audit(ts_ms,who,what) VALUES(?,?,?)", {now_ms(), who, what});
  log_info("audit: {} {}", who, what);
}

fs::path FriendServer::media_path(const std::string& id) const { return opt_.data_dir / "media" / (id + ".bin"); }

// ---------------------------------------------------------------- admin ops

std::optional<std::string> FriendServer::create_group(const std::string& name, std::string* err) {
  auto& d = *impl_->db;
  if (name.empty() || name.size() > 40) { if (err) *err = "group name must be 1-40 characters"; return std::nullopt; }
  std::string code = std::format("{}-{}-{}", crypto::random_code(4, kCodeAlphabet), crypto::random_code(4, kCodeAlphabet),
                                 crypto::random_code(2, kCodeAlphabet));
  try {
    d.run("INSERT INTO groups(name,invite_code,created_ms) VALUES(?,?,?)", {name, code, now_ms()});
  } catch (const std::exception&) {
    if (err) *err = "a group with that name already exists";
    return std::nullopt;
  }
  audit("admin", "created group " + name);
  return code;
}

std::optional<NewUser> FriendServer::issue_device(const std::string& username, std::string* err) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT id, role FROM users WHERE username=?");
  s.bind(1, username);
  if (!s.step()) { if (err) *err = "no such user"; return std::nullopt; }
  int64_t uid = s.i64(0);
  std::string role = s.str(1);
  auto dev = crypto::make_client_cert(impl_->ca, username, role, 365);  // decided: 1-year friend certificate
  if (!dev) { if (err) *err = "could not create the device certificate"; return std::nullopt; }
  NewUser nu;
  nu.username = username;
  nu.device = *dev;
  nu.fingerprint = crypto::cert_fingerprint_pem(dev->cert_pem);
  auto exp = crypto::cert_not_after_unix(dev->cert_pem).value_or(0) * 1000;
  d.run("INSERT INTO devices(user_id,fingerprint,expires_ms,created_ms) VALUES(?,?,?,?)", {uid, nu.fingerprint, exp, now_ms()});
  std::string pw = crypto::random_code(16, kCodeAlphabet);
  auto p12 = crypto::make_pkcs12(*dev, impl_->ca.cert_pem, "Lobby Tapes " + username, pw);
  if (!p12) { if (err) *err = "could not bundle the certificate"; return std::nullopt; }
  json setup = {{"type", "gamelayers-setup"}, {"schema", 1}, {"role", role}, {"username", username},
                {"server_url", impl_->server_url}, {"ca_pem", impl_->ca.cert_pem},
                {"p12_base64", crypto::base64(*p12)}, {"p12_password", pw}, {"server_build", this_build().build}};
  nu.setup_json = setup.dump(2);
  audit("admin", "issued device certificate for " + username);
  return nu;
}

std::optional<NewUser> FriendServer::add_user(const std::string& username, const std::string& group,
                                              const std::string& role, int64_t cap, std::string* err) {
  auto& d = *impl_->db;
  if (!valid_username(username)) { if (err) *err = "user names are 2-32 letters, digits, '.', '-' or '_'"; return std::nullopt; }
  if (role != "member" && role != "owner") { if (err) *err = "role must be member or owner"; return std::nullopt; }
  if (cap <= 0) cap = opt_.default_weekly_cap;
  int64_t gid = 0;
  {
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT id FROM groups WHERE name=?");
    g.bind(1, group);
    if (!g.step()) { if (err) *err = "no such group: " + group; return std::nullopt; }
    gid = g.i64(0);
    Stmt sum(d.raw(), "SELECT COALESCE(SUM(weekly_cap_bytes),0) FROM users");
    sum.step();
    if (sum.i64(0) + cap > opt_.multicam_share_bytes) {
      if (err) *err = std::format("weekly caps would total {} but only {} is set aside for multi-cam copies",
                                  format_bytes(static_cast<uint64_t>(sum.i64(0) + cap)), format_bytes(static_cast<uint64_t>(opt_.multicam_share_bytes)));
      return std::nullopt;
    }
  }
  std::string pw = crypto::random_code(12, kCodeAlphabet);
  try {
    d.run("INSERT INTO users(username,pass_hash,role,group_id,weekly_cap_bytes,created_ms) VALUES(?,?,?,?,?,?)",
          {username, crypto::hash_password(pw, opt_.pbkdf2_iterations), role, gid, cap, now_ms()});
  } catch (const std::exception&) {
    if (err) *err = "user already exists";
    return std::nullopt;
  }
  if (role == "owner") d.run("UPDATE groups SET owner_id=? WHERE id=?", {d.last_id(), gid});
  audit("admin", std::format("added {} to {} as {}", username, group, role));
  auto nu = issue_device(username, err);
  if (!nu) return std::nullopt;
  nu->temp_password = pw;
  return nu;
}

std::optional<std::string> FriendServer::reset_password(const std::string& username, std::string* err) {
  std::string pw = crypto::random_code(12, kCodeAlphabet);
  if (impl_->db->run("UPDATE users SET pass_hash=?, must_change_password=1 WHERE username=?",
                     {crypto::hash_password(pw, opt_.pbkdf2_iterations), username}) == 0) {
    if (err) *err = "no such user";
    return std::nullopt;
  }
  impl_->db->run("DELETE FROM tokens WHERE user_id=(SELECT id FROM users WHERE username=?)", {username});
  audit("admin", "reset password for " + username);
  return pw;
}

bool FriendServer::set_weekly_cap(const std::string& username, int64_t bytes, std::string* err) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT COALESCE(SUM(weekly_cap_bytes),0) FROM users WHERE username<>?");
  s.bind(1, username);
  s.step();
  if (bytes <= 0 || s.i64(0) + bytes > opt_.multicam_share_bytes) {
    if (err) *err = std::format("caps may total at most {}", format_bytes(static_cast<uint64_t>(opt_.multicam_share_bytes)));
    return false;
  }
  if (d.run("UPDATE users SET weekly_cap_bytes=? WHERE username=?", {bytes, username}) == 0) { if (err) *err = "no such user"; return false; }
  audit("admin", std::format("set weekly cap of {} to {}", username, format_bytes(static_cast<uint64_t>(bytes))));
  return true;
}

bool FriendServer::revoke_device(const std::string& fp, std::string* err) {
  if (impl_->db->run("UPDATE devices SET revoked=1 WHERE fingerprint=?", {fp}) == 0) { if (err) *err = "no such device"; return false; }
  impl_->db->run("DELETE FROM tokens WHERE fingerprint=?", {fp});
  audit("admin", "revoked device " + fp.substr(0, 12));
  return true;
}

std::optional<std::string> FriendServer::pending_admin() { return impl_->db->get_setting("admin_pending_fp"); }

std::optional<AdminPairing> FriendServer::accept_admin(std::string* err) {
  auto& d = *impl_->db;
  auto pending = d.get_setting("admin_pending_fp");
  if (!pending || pending->empty()) { if (err) *err = "no admin is waiting: connect from the admin panel first"; return std::nullopt; }
  std::string secret = crypto::random_bytes(20);
  AdminPairing p;
  p.totp_secret_b32 = crypto::base32(secret);
  p.totp_uri = crypto::totp_uri(secret, "admin", "LobbyTapes");
  p.admin_fingerprint = *pending;
  json hashes = json::array();
  for (int i = 0; i < 8; ++i) {
    std::string c = crypto::random_code(10, kCodeAlphabet);
    p.recovery_codes.push_back(c);
    hashes.push_back(crypto::sha256_hex(c));
  }
  d.set_setting("admin_fp", *pending);
  d.set_setting("admin_totp", crypto::hex(secret));
  d.set_setting("admin_recovery", hashes.dump());
  d.set_setting("admin_pending_fp", "");
  d.run("DELETE FROM tokens WHERE kind='admin'");
  audit("console", "accepted admin key " + pending->substr(0, 12));
  return p;
}

int64_t FriendServer::stored_bytes(const std::string& where, const std::vector<std::string>& args) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT COALESCE(SUM(bytes_received),0) FROM uploads WHERE status<>'deleted'" + (where.empty() ? "" : " AND " + where));
  for (size_t i = 0; i < args.size(); ++i) s.bind(static_cast<int>(i + 1), args[i]);
  s.step();
  return s.i64(0);
}

void FriendServer::delete_upload(const std::string& id, const std::string& why) {
  std::error_code ec;
  fs::remove(media_path(id), ec);
  impl_->db->run("UPDATE uploads SET status='deleted' WHERE id=?", {id});
  log_info("deleted upload {} ({})", id, why);
}

json FriendServer::status() {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  auto count = [&](const char* sql) { Stmt s(d.raw(), sql); s.step(); return s.i64(0); };
  int64_t multicam = stored_bytes("kind='multicam'");
  int64_t full = stored_bytes("kind='full'");
  return {{"build", build_to_json(this_build())},
          {"users", count("SELECT COUNT(*) FROM users")},
          {"groups", count("SELECT COUNT(*) FROM groups")},
          {"media", {{"cap_bytes", opt_.media_cap_bytes}, {"used_bytes", multicam + full},
                     {"multicam_bytes", multicam}, {"multicam_share_bytes", opt_.multicam_share_bytes},
                     {"full_bytes", full}, {"full_reserve_bytes", opt_.full_reserve_bytes}}},
          {"retention_days", opt_.retention_days},
          {"admin_paired", d.get_setting("admin_fp").value_or("") != ""}};
}

json FriendServer::list_users() {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  json out = json::array();
  Stmt s(d.raw(), "SELECT u.id,u.username,u.role,COALESCE(g.name,''),u.weekly_cap_bytes FROM users u LEFT JOIN groups g ON g.id=u.group_id ORDER BY u.username");
  while (s.step()) {
    json devs = json::array();
    Stmt dv(d.raw(), "SELECT fingerprint,revoked,expires_ms,COALESCE(machine_id,'') FROM devices WHERE user_id=?");
    dv.bind(1, s.i64(0));
    while (dv.step()) devs.push_back({{"fingerprint", dv.str(0)}, {"revoked", dv.i64(1) != 0}, {"expires_utc", utc_iso(dv.i64(2))}, {"bound", !dv.str(3).empty()}});
    int64_t used = stored_bytes("kind='multicam' AND user_id=?", {std::to_string(s.i64(0))});
    out.push_back({{"username", s.str(1)}, {"role", s.str(2)}, {"group", s.str(3)}, {"weekly_cap_bytes", s.i64(4)},
                   {"used_bytes", used}, {"devices", devs}});
  }
  return out;
}

void FriendServer::maintenance() {
  auto& d = *impl_->db;
  int64_t now = now_ms();
  d.run("DELETE FROM tokens WHERE expires_ms<?", {now});
  d.run("DELETE FROM lockouts WHERE until_ms<? AND failures>=5", {now});
  std::vector<std::pair<std::string, std::string>> doomed;  // id, why
  {
    std::lock_guard lk(d.mutex());
    // Retention: 7 days for all shared media.
    Stmt old(d.raw(), "SELECT id FROM uploads WHERE status<>'deleted' AND created_ms<?");
    old.bind(1, now - static_cast<int64_t>(opt_.retention_days) * 86400000LL);
    while (old.step()) doomed.push_back({old.str(0), "retention"});
    // Uploads that stalled for a day.
    Stmt stale(d.raw(), "SELECT id FROM uploads WHERE status='uploading' AND created_ms<?");
    stale.bind(1, now - 86400000LL);
    while (stale.step()) doomed.push_back({stale.str(0), "upload never finished"});
  }
  for (auto& [id, why] : doomed) delete_upload(id, why);
  // Full-quality reserve, then the whole media cap: oldest first.
  auto trim = [&](const char* kind, int64_t limit) {
    while (true) {
      int64_t used = kind ? stored_bytes(std::string("kind='") + kind + "'") : stored_bytes("");
      if (used <= limit) break;
      std::string id;
      {
        std::lock_guard lk(d.mutex());
        Stmt s(d.raw(), std::string("SELECT id FROM uploads WHERE status<>'deleted'") + (kind ? std::string(" AND kind='") + kind + "'" : "") + " ORDER BY created_ms LIMIT 1");
        if (!s.step()) break;
        id = s.str(0);
      }
      delete_upload(id, "over cap");
    }
  };
  trim("full", opt_.full_reserve_bytes);
  trim(nullptr, opt_.media_cap_bytes);
}

// ---------------------------------------------------------------- auth

std::string FriendServer::peer_fingerprint(const httplib::Request& req) {
  if (!req.ssl) return {};
  X509* c = SSL_get1_peer_certificate(const_cast<SSL*>(req.ssl));
  if (!c) return {};
  unsigned char* der = nullptr;
  int n = i2d_X509(c, &der);
  std::string fp;
  if (n > 0) {
    fp = crypto::cert_fingerprint_der(std::string(reinterpret_cast<char*>(der), static_cast<size_t>(n)));
    OPENSSL_free(der);
  }
  X509_free(c);
  return fp;
}

std::string FriendServer::peer_role(const httplib::Request& req) {
  if (!req.ssl) return {};
  X509* c = SSL_get1_peer_certificate(const_cast<SSL*>(req.ssl));
  if (!c) return {};
  char buf[128] = {0};
  X509_NAME_get_text_by_NID(X509_get_subject_name(c), NID_organizationalUnitName, buf, sizeof buf);
  X509_free(c);
  return buf;
}

bool FriendServer::locked_out(const std::string& src) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT failures, until_ms FROM lockouts WHERE source=?");
  s.bind(1, src);
  return s.step() && s.i64(0) >= 5 && s.i64(1) > now_ms();
}
void FriendServer::note_failure(const std::string& src) {
  impl_->db->run("INSERT INTO lockouts(source,failures,until_ms) VALUES(?,1,?) ON CONFLICT(source) DO UPDATE SET failures=failures+1, until_ms=excluded.until_ms",
                 {src, now_ms() + 15 * 60 * 1000});
}
void FriendServer::clear_failures(const std::string& src) { impl_->db->run("DELETE FROM lockouts WHERE source=?", {src}); }

std::optional<FriendServer::Caller> FriendServer::auth(const httplib::Request& req, httplib::Response& res, bool admin) {
  std::string fp = peer_fingerprint(req);
  std::string h = req.get_header_value("Authorization");
  if (fp.empty()) { error(res, 401, "a device certificate is required"); return std::nullopt; }
  if (h.rfind("Bearer ", 0) != 0) { error(res, 401, "sign in first"); return std::nullopt; }
  std::string token = h.substr(7);
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT t.user_id, t.kind, t.fingerprint, t.expires_ms FROM tokens t WHERE t.token=?");
  s.bind(1, crypto::sha256_hex(token));
  if (!s.step() || s.i64(3) < now_ms() || s.str(2) != fp) { error(res, 401, "session expired, sign in again"); return std::nullopt; }
  Caller c;
  c.fingerprint = fp;
  if (s.str(1) == "admin") {
    if (!admin || d.get_setting("admin_fp").value_or("") != fp) { error(res, 403, "admin only"); return std::nullopt; }
    c.admin = true; c.username = "admin"; c.role = "admin";
    return c;
  }
  if (admin) { error(res, 403, "admin only"); return std::nullopt; }
  c.user_id = s.i64(0);
  Stmt u(d.raw(), "SELECT u.username,u.role,COALESCE(u.group_id,0) FROM users u JOIN devices dv ON dv.user_id=u.id WHERE u.id=? AND dv.fingerprint=? AND dv.revoked=0");
  u.bind(1, c.user_id).bind(2, fp);
  if (!u.step()) { error(res, 401, "this device has been revoked"); return std::nullopt; }
  c.username = u.str(0); c.role = u.str(1); c.group_id = u.i64(2);
  return c;
}

// ---------------------------------------------------------------- routes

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

  // ---- public (still needs a valid CA-signed certificate at the TLS layer)
  http.Get("/api/version", [](const httplib::Request&, httplib::Response& res) {
    reply(res, 200, build_to_json(this_build()));
  });

  http.Post("/api/login", [this, &d](const httplib::Request& req, httplib::Response& res) {
    std::string src = req.remote_addr;
    if (locked_out(src)) return error(res, 429, "too many failed attempts, try again in 15 minutes");
    auto b = body_json(req);
    std::string fp = peer_fingerprint(req);
    if (!b || fp.empty()) return error(res, 400, "bad request");
    std::string user = b->value("username", ""), pw = b->value("password", ""), machine = b->value("machine_id", "");
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT u.id,u.pass_hash,u.must_change_password,dv.revoked,COALESCE(dv.machine_id,''),dv.expires_ms "
                    "FROM users u JOIN devices dv ON dv.user_id=u.id WHERE u.username=? AND dv.fingerprint=?");
    s.bind(1, user).bind(2, fp);
    if (!s.step() || !crypto::verify_password(pw, s.str(1))) {
      note_failure(src);
      return error(res, 401, "wrong user name or password, or this certificate belongs to someone else");
    }
    if (s.i64(3)) return error(res, 401, "this device has been revoked");
    if (s.i64(5) < now_ms()) return error(res, 401, "this device certificate has expired; ask your admin for a new setup file");
    // The setup file works on one PC: bind the certificate to the first machine that uses it.
    if (!s.str(4).empty() && !machine.empty() && s.str(4) != machine) return error(res, 403, "this setup file is already used on another PC");
    if (s.str(4).empty() && !machine.empty()) d.run("UPDATE devices SET machine_id=? WHERE fingerprint=?", {machine, fp});
    clear_failures(src);
    std::string token = crypto::random_token();
    d.run("INSERT INTO tokens(token,user_id,kind,fingerprint,expires_ms) VALUES(?,?,?,?,?)",
          {crypto::sha256_hex(token), s.i64(0), std::string("user"), fp, now_ms() + opt_.session_hours * 3600000LL});
    int client_build = b->value("client_build", 0);
    reply(res, 200, {{"token", token}, {"must_change_password", s.i64(2) != 0}, {"server", build_to_json(this_build())},
                     {"build_match", describe_match(compare_builds(client_build, this_build().build), client_build, this_build().build)}});
  });

  http.Post("/api/password", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    std::string old_pw = b ? b->value("old_password", "") : "", new_pw = b ? b->value("new_password", "") : "";
    if (new_pw.size() < 8) return error(res, 400, "use at least 8 characters");
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT pass_hash FROM users WHERE id=?");
    s.bind(1, c->user_id);
    if (!s.step() || !crypto::verify_password(old_pw, s.str(0))) return error(res, 401, "current password is wrong");
    d.run("UPDATE users SET pass_hash=?, must_change_password=0 WHERE id=?", {crypto::hash_password(new_pw, opt_.pbkdf2_iterations), c->user_id});
    reply(res, 200, {{"ok", true}});
  });

  http.Get("/api/me", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT u.weekly_cap_bytes, COALESCE(g.name,''), COALESCE(g.invite_code,'') FROM users u LEFT JOIN groups g ON g.id=u.group_id WHERE u.id=?");
    s.bind(1, c->user_id);
    s.step();
    int64_t cap = s.i64(0);
    int64_t used = stored_bytes("kind='multicam' AND user_id=?", {std::to_string(c->user_id)});
    reply(res, 200, {{"username", c->username}, {"role", c->role}, {"group", s.str(1)},
                     {"invite_code", c->role == "owner" ? s.str(2) : ""},
                     {"weekly_cap_bytes", cap}, {"used_bytes", used}, {"cap_warning", used * 100 >= cap * 80},
                     {"week_resets_utc", utc_iso(week_start_ms(now_ms()) + 7 * 86400000LL)},
                     {"server", build_to_json(this_build())}});
  });

  http.Post("/api/groups/join", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    std::string code = b ? b->value("invite_code", "") : "";
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT id,name FROM groups WHERE invite_code=?");
    g.bind(1, code);
    if (!g.step()) return error(res, 404, "that invite code doesn't match a group");
    d.run("UPDATE users SET group_id=? WHERE id=?", {g.i64(0), c->user_id});
    audit(c->username, "joined group " + g.str(1));
    reply(res, 200, {{"group", g.str(1)}});
  });

  http.Post("/api/presence", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b) return error(res, 400, "bad request");
    std::string state = b->value("state", "idle");
    if (state != "idle" && state != "queue" && state != "in_game") return error(res, 400, "state must be idle, queue or in_game");
    d.run("INSERT INTO presence(user_id,game_id,match_key,state,client_build,updated_ms) VALUES(?,?,?,?,?,?) "
          "ON CONFLICT(user_id) DO UPDATE SET game_id=excluded.game_id, match_key=excluded.match_key, state=excluded.state, "
          "client_build=excluded.client_build, updated_ms=excluded.updated_ms",
          {c->user_id, b->value("game_id", ""), b->value("match_key", ""), state, static_cast<int64_t>(b->value("client_build", 0)), now_ms()});
    reply(res, 200, {{"ok", true}, {"server_build", this_build().build}});
  });

  http.Get("/api/group", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    if (!c->group_id) return error(res, 404, "you're not in a group yet");
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT name FROM groups WHERE id=?");
    g.bind(1, c->group_id);
    g.step();
    json members = json::array();
    std::map<std::string, json> matches;  // match_key -> usernames
    Stmt s(d.raw(), "SELECT u.username,u.role,COALESCE(p.state,'offline'),COALESCE(p.game_id,''),COALESCE(p.match_key,''),COALESCE(p.updated_ms,0),COALESCE(p.client_build,0) "
                    "FROM users u LEFT JOIN presence p ON p.user_id=u.id WHERE u.group_id=? ORDER BY u.username");
    s.bind(1, c->group_id);
    int64_t now = now_ms();
    while (s.step()) {
      bool fresh = now - s.i64(5) < kPresenceFreshMs;
      std::string state = fresh ? s.str(2) : "offline";
      members.push_back({{"username", s.str(0)}, {"role", s.str(1)}, {"state", state}, {"game_id", fresh ? s.str(3) : ""},
                         {"client_build", s.i64(6)}, {"build_matches", s.i64(6) == this_build().build}});
      if (fresh && state == "in_game" && !s.str(4).empty()) {
        auto& m = matches[s.str(4)];
        if (m.is_null()) m = {{"match_key", s.str(4)}, {"game_id", s.str(3)}, {"members", json::array()}};
        m["members"].push_back(s.str(0));
      }
    }
    json multicam = json::array();
    for (auto& [k, m] : matches) if (m["members"].size() >= 2) multicam.push_back(m);
    reply(res, 200, {{"group", g.str(0)}, {"members", members}, {"multicam_live", multicam}});
  });

  // ---- uploads: multi-cam copies (720p, after each game) and full-quality ranges
  http.Post("/api/uploads", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b || !c->group_id) return error(res, 400, "bad request or not in a group");
    std::string kind = b->value("kind", "multicam");
    int64_t bytes = b->value("bytes", int64_t{0});
    if ((kind != "multicam" && kind != "full") || bytes <= 0) return error(res, 400, "kind must be multicam or full, with a size");
    std::string session_id = b->value("session_id", "");
    if (session_id.empty()) return error(res, 400, "session_id is required");
    int64_t request_id = 0;
    if (kind == "multicam") {
      std::lock_guard lk(d.mutex());
      Stmt cap(d.raw(), "SELECT weekly_cap_bytes FROM users WHERE id=?");
      cap.bind(1, c->user_id);
      cap.step();
      int64_t limit = cap.i64(0);
      if (bytes > limit) return error(res, 413, "this copy is bigger than your whole weekly cap");
      bool auto_free = b->value("free_oldest", true);
      while (stored_bytes("kind='multicam' AND user_id=?", {std::to_string(c->user_id)}) + bytes > limit) {
        if (!auto_free) return reply(res, 409, {{"error", "weekly upload cap reached"}, {"cap_bytes", limit}});
        Stmt o(d.raw(), "SELECT id FROM uploads WHERE user_id=? AND kind='multicam' AND status<>'deleted' ORDER BY created_ms LIMIT 1");
        o.bind(1, c->user_id);
        if (!o.step()) break;
        delete_upload(o.str(0), "weekly cap: oldest removed");
      }
    } else {
      request_id = b->value("request_id", int64_t{0});
      std::lock_guard lk(d.mutex());
      Stmt r(d.raw(), "SELECT owner_id,status FROM requests WHERE id=?");
      r.bind(1, request_id);
      if (!r.step() || r.i64(0) != c->user_id) return error(res, 403, "full-quality uploads answer a request made to you");
      if (r.str(1) != "pending") return error(res, 409, "that request is already " + r.str(1));
      if (bytes > opt_.full_reserve_bytes) return error(res, 413, "bigger than the full-quality reserve");
    }
    std::string id = crypto::random_token(12);
    d.run("INSERT INTO uploads(id,user_id,group_id,session_id,game_id,match_key,kind,request_id,start_utc,duration_ms,"
          "range_start_ms,range_end_ms,tracks,bytes_expected,created_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
          {id, c->user_id, c->group_id, session_id, b->value("game_id", ""), b->value("match_key", ""), kind, request_id,
           b->value("start_utc", ""), b->value("duration_ms", int64_t{0}), b->value("range_start_ms", int64_t{0}),
           b->value("range_end_ms", int64_t{0}), b->value("tracks", json::array()).dump(), bytes, now_ms()});
    if (kind == "full") d.run("UPDATE requests SET status='uploading', upload_id=? WHERE id=?", {id, request_id});
    std::ofstream(media_path(id), std::ios::binary | std::ios::trunc);
    reply(res, 201, {{"id", id}, {"offset", 0}, {"chunk_bytes", opt_.max_chunk_bytes}});
  });

  http.Get(R"(/api/uploads/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT bytes_received,bytes_expected,status FROM uploads WHERE id=? AND user_id=?");
    s.bind(1, std::string(req.matches[1])).bind(2, c->user_id);
    if (!s.step()) return error(res, 404, "no such upload");
    reply(res, 200, {{"offset", s.i64(0)}, {"bytes", s.i64(1)}, {"status", s.str(2)}});
  });

  http.Put(R"(/api/uploads/([0-9a-f]+))", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::string id = req.matches[1];
    int64_t offset = req.has_param("offset") ? std::stoll(req.get_param_value("offset")) : -1;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT bytes_received,bytes_expected,status,kind,COALESCE(request_id,0) FROM uploads WHERE id=? AND user_id=?");
    s.bind(1, id).bind(2, c->user_id);
    if (!s.step()) return error(res, 404, "no such upload");
    int64_t got = s.i64(0), want = s.i64(1);
    if (s.str(2) != "uploading") return error(res, 409, "upload is " + s.str(2));
    // Resumable: the client sends the offset it thinks it is at; a mismatch tells it where to resume.
    if (offset != got) return reply(res, 409, {{"error", "offset mismatch"}, {"offset", got}});
    int64_t n = static_cast<int64_t>(req.body.size());
    if (n == 0 || got + n > want) return error(res, 400, "chunk is empty or runs past the declared size");
    if (stored_bytes("") + n > opt_.media_cap_bytes) {
      maintenance();
      if (stored_bytes("") + n > opt_.media_cap_bytes) return error(res, 507, "server storage is full");
    }
    {
      std::fstream f(media_path(id), std::ios::binary | std::ios::in | std::ios::out);
      if (!f) return error(res, 500, "cannot open media file");
      f.seekp(got);
      f.write(req.body.data(), n);
      if (!f) return error(res, 500, "write failed");
    }
    got += n;
    std::string status = "uploading";
    if (got == want) {
      status = s.str(3) == "full" ? "awaiting_owner" : "ready";
      if (s.str(3) == "full") d.run("UPDATE requests SET status='awaiting_owner' WHERE id=?", {s.i64(4)});
    }
    d.run("UPDATE uploads SET bytes_received=?, status=? WHERE id=?", {got, status, id});
    reply(res, 200, {{"offset", got}, {"status", status}});
  });

  http.Get(R"(/api/uploads/([0-9a-f]+)/media)", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::string id = req.matches[1];
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT group_id,status,kind,user_id FROM uploads WHERE id=?");
    s.bind(1, id);
    if (!s.step() || s.i64(0) != c->group_id) return error(res, 404, "no such video");
    bool own = s.i64(3) == c->user_id;
    // Downloads need owner consent: full-quality copies only once the owner approved.
    if (s.str(1) != "ready" && !(own && s.str(1) == "awaiting_owner")) return error(res, 409, "not available yet: " + s.str(1));
    res.set_file_content(media_path(id).string(), "video/mp4");
  });

  http.Get("/api/multicam", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::string key = req.get_param_value("match_key");
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT up.id,u.username,up.session_id,up.game_id,up.match_key,up.start_utc,up.duration_ms,up.tracks,up.bytes_expected,up.kind,up.range_start_ms,up.range_end_ms "
                    "FROM uploads up JOIN users u ON u.id=up.user_id WHERE up.group_id=? AND up.status='ready' AND (?='' OR up.match_key=?) ORDER BY up.created_ms DESC LIMIT 200");
    s.bind(1, c->group_id).bind(2, key).bind(3, key);
    json out = json::array();
    while (s.step()) {
      json tracks = json::array();
      try { tracks = json::parse(s.str(7)); } catch (...) {}
      out.push_back({{"id", s.str(0)}, {"owner", s.str(1)}, {"session_id", s.str(2)}, {"game_id", s.str(3)}, {"match_key", s.str(4)},
                     {"start_utc", s.str(5)}, {"duration_ms", s.i64(6)}, {"tracks", tracks}, {"bytes", s.i64(8)},
                     {"kind", s.str(9)}, {"range_start_ms", s.i64(10)}, {"range_end_ms", s.i64(11)}});
    }
    reply(res, 200, {{"videos", out}});
  });

  // ---- full-quality requests: visible to the whole group
  http.Post("/api/requests", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b) return error(res, 400, "bad request");
    int64_t a = b->value("range_start_ms", int64_t{-1}), z = b->value("range_end_ms", int64_t{-1});
    if (a < 0 || z <= a || z - a > 30 * 60 * 1000) return error(res, 400, "pick a range of up to 30 minutes");
    std::lock_guard lk(d.mutex());
    Stmt o(d.raw(), "SELECT id FROM users WHERE username=? AND group_id=?");
    o.bind(1, b->value("owner", "")).bind(2, c->group_id);
    if (!o.step()) return error(res, 404, "that friend isn't in your group");
    if (o.i64(0) == c->user_id) return error(res, 400, "that's your own footage");
    d.run("INSERT INTO requests(group_id,requester_id,owner_id,session_id,match_key,range_start_ms,range_end_ms,est_bytes,created_ms) VALUES(?,?,?,?,?,?,?,?,?)",
          {c->group_id, c->user_id, o.i64(0), b->value("session_id", ""), b->value("match_key", ""), a, z, b->value("est_bytes", int64_t{0}), now_ms()});
    int64_t rid = d.last_id();
    audit(c->username, std::format("requested full quality #{}", rid));
    reply(res, 201, {{"id", rid}, {"status", "pending"}});
  });

  http.Get("/api/requests", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT r.id,rq.username,ow.username,r.session_id,r.match_key,r.range_start_ms,r.range_end_ms,r.est_bytes,r.status,COALESCE(r.upload_id,''),r.created_ms "
                    "FROM requests r JOIN users rq ON rq.id=r.requester_id JOIN users ow ON ow.id=r.owner_id WHERE r.group_id=? ORDER BY r.created_ms DESC LIMIT 100");
    s.bind(1, c->group_id);
    json out = json::array();
    while (s.step())
      out.push_back({{"id", s.i64(0)}, {"requester", s.str(1)}, {"owner", s.str(2)}, {"session_id", s.str(3)}, {"match_key", s.str(4)},
                     {"range_start_ms", s.i64(5)}, {"range_end_ms", s.i64(6)}, {"est_bytes", s.i64(7)}, {"status", s.str(8)},
                     {"upload_id", s.str(9)}, {"created_utc", utc_iso(s.i64(10))}, {"for_me", s.str(2) == c->username}});
    reply(res, 200, {{"requests", out}});
  });

  http.Post(R"(/api/requests/(\d+)/decision)", [this, &d](const httplib::Request& req, httplib::Response& res) {
    auto c = auth(req, res, false);
    if (!c) return;
    auto b = body_json(req);
    if (!b || !b->contains("approve")) return error(res, 400, "send {\"approve\": true|false}");
    bool approve = (*b)["approve"].get<bool>();
    int64_t id = std::stoll(req.matches[1]);
    std::string upload;
    {
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT owner_id,status,COALESCE(upload_id,'') FROM requests WHERE id=?");
      s.bind(1, id);
      if (!s.step() || s.i64(0) != c->user_id) return error(res, 404, "no such request for you");
      if (s.str(1) == "approved" || s.str(1) == "declined") return error(res, 409, "already " + s.str(1));
      upload = s.str(2);
    }
    if (approve) {
      if (upload.empty()) return error(res, 409, "nothing uploaded yet");
      d.run("UPDATE requests SET status='approved' WHERE id=?", {id});
      d.run("UPDATE uploads SET status='ready' WHERE id=? AND status='awaiting_owner'", {upload});
    } else {
      // Declined: the server deletes whatever was uploaded.
      if (!upload.empty()) delete_upload(upload, "owner declined");
      d.run("UPDATE requests SET status='declined' WHERE id=?", {id});
    }
    audit(c->username, std::format("{} request #{}", approve ? "approved" : "declined", id));
    reply(res, 200, {{"status", approve ? "approved" : "declined"}});
  });

  // ---- admin: admin certificate + one-time code
  http.Post("/admin/login", [this, &d](const httplib::Request& req, httplib::Response& res) {
    std::string src = "admin:" + req.remote_addr;
    if (locked_out(src)) return error(res, 429, "too many failed attempts, try again in 15 minutes");
    std::string fp = peer_fingerprint(req);
    if (peer_role(req) != "admin") return error(res, 403, "admin certificate required");
    std::string pinned = d.get_setting("admin_fp").value_or("");
    if (pinned.empty()) {
      d.set_setting("admin_pending_fp", fp);
      return reply(res, 202, {{"status", "pending"}, {"fingerprint", fp},
                              {"message", "Waiting for approval. On the server console run: gl_server --accept-admin"}});
    }
    if (fp != pinned) return error(res, 403, "this admin key is not the paired one");
    auto b = body_json(req);
    std::string code = b ? b->value("code", "") : "";
    std::string secret_hex = d.get_setting("admin_totp").value_or("");
    std::string secret;
    for (size_t i = 0; i + 1 < secret_hex.size(); i += 2) secret += static_cast<char>(std::stoi(secret_hex.substr(i, 2), nullptr, 16));
    bool ok = crypto::totp_verify(secret, code, now_ms() / 1000);
    if (!ok && code.size() == 10) {  // one-time recovery code
      json codes = json::parse(d.get_setting("admin_recovery").value_or("[]"));
      std::string h = crypto::sha256_hex(code);
      for (auto it = codes.begin(); it != codes.end(); ++it)
        if (*it == h) { codes.erase(it); ok = true; d.set_setting("admin_recovery", codes.dump()); audit("admin", "used a recovery code"); break; }
    }
    if (!ok) { note_failure(src); return error(res, 401, "wrong one-time code"); }
    clear_failures(src);
    std::string token = crypto::random_token();
    d.run("INSERT INTO tokens(token,user_id,kind,fingerprint,expires_ms) VALUES(?,?,?,?,?)",
          {crypto::sha256_hex(token), int64_t{0}, std::string("admin"), fp, now_ms() + opt_.admin_session_hours * 3600000LL});
    reply(res, 200, {{"token", token}, {"server", build_to_json(this_build())}});
  });

  http.Get("/admin/status", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    reply(res, 200, status());
  });
  http.Get("/admin/users", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    reply(res, 200, {{"users", list_users()}});
  });
  http.Post("/admin/groups", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    auto b = body_json(req);
    std::string err;
    auto code = create_group(b ? b->value("name", "") : "", &err);
    if (!code) return error(res, 400, err);
    reply(res, 201, {{"invite_code", *code}});
  });
  http.Post("/admin/users", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    auto b = body_json(req);
    if (!b) return error(res, 400, "bad request");
    std::string err;
    auto nu = add_user(b->value("username", ""), b->value("group", ""), b->value("role", "member"),
                       static_cast<int64_t>(b->value("weekly_cap_gb", 9.0) * GB), &err);
    if (!nu) return error(res, 400, err);
    reply(res, 201, {{"username", nu->username}, {"temp_password", nu->temp_password}, {"setup_file", json::parse(nu->setup_json)},
                     {"fingerprint", nu->fingerprint}});
  });
  http.Post(R"(/admin/users/([A-Za-z0-9_.\-]+)/reset-password)", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    std::string err;
    auto pw = reset_password(req.matches[1], &err);
    if (!pw) return error(res, 404, err);
    reply(res, 200, {{"temp_password", *pw}});
  });
  http.Post(R"(/admin/users/([A-Za-z0-9_.\-]+)/cap)", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    auto b = body_json(req);
    std::string err;
    if (!b || !set_weekly_cap(req.matches[1], static_cast<int64_t>(b->value("weekly_cap_gb", 0.0) * GB), &err)) return error(res, 400, err);
    reply(res, 200, {{"ok", true}});
  });
  http.Post(R"(/admin/users/([A-Za-z0-9_.\-]+)/device)", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    std::string err;
    auto nu = issue_device(req.matches[1], &err);
    if (!nu) return error(res, 404, err);
    reply(res, 201, {{"setup_file", json::parse(nu->setup_json)}, {"fingerprint", nu->fingerprint}});
  });
  http.Post(R"(/admin/devices/([0-9a-f]+)/revoke)", [this](const httplib::Request& req, httplib::Response& res) {
    if (!auth(req, res, true)) return;
    std::string err;
    if (!revoke_device(req.matches[1], &err)) return error(res, 404, err);
    reply(res, 200, {{"ok", true}});
  });
}

// ---------------------------------------------------------------- lifecycle

bool FriendServer::start(std::string* err) {
  if (!impl_->db && !open(err)) return false;
  auto cert = (opt_.data_dir / "server.pem").string();
  auto key = (opt_.data_dir / "server.key").string();
  auto ca = ca_path().string();
  impl_->http = std::make_unique<httplib::SSLServer>(cert.c_str(), key.c_str(), ca.c_str());
  if (!impl_->http->is_valid()) { if (err) *err = "TLS setup failed: check server.pem, server.key and ca.pem"; return false; }
  routes();
  auto try_bind = [&](const std::string& addr) {
    return opt_.port == 0 ? impl_->http->bind_to_any_port(addr) : (impl_->http->bind_to_port(addr, opt_.port) ? opt_.port : -1);
  };
  port_ = try_bind(opt_.bind);
  // "::" serves IPv6 and IPv4 together (clients that try IPv6 first don't
  // wait for a timeout). A machine without IPv6 falls back to IPv4.
  if (port_ <= 0 && opt_.bind == "::") {
    impl_->http->stop();  // a failed bind leaves httplib's server "decommissioned"; this resets it
    port_ = try_bind("0.0.0.0");
    if (port_ > 0) log_info("no IPv6 here: listening on IPv4 only");
  }
  if (port_ <= 0) { if (err) *err = std::format("cannot listen on {}:{}", opt_.bind, opt_.port); return false; }
  running_ = true;
  thread_ = std::thread([this] { impl_->http->listen_after_bind(); });
  maint_ = std::thread([this] {
    std::unique_lock lk(impl_->maint_mu);
    while (running_) {
      lk.unlock();
      try { maintenance(); } catch (const std::exception& e) { log_error("maintenance: {}", e.what()); }
      lk.lock();
      impl_->maint_cv.wait_for(lk, std::chrono::minutes(10), [this] { return !running_; });
    }
  });
  impl_->http->wait_until_ready();
  log_info("Lobby Tapes server {} listening on {}:{}", version_full(), opt_.bind, port_);
  return true;
}

void FriendServer::stop() {
  if (!running_.exchange(false)) return;
  if (impl_->http) impl_->http->stop();
  impl_->maint_cv.notify_all();
  if (thread_.joinable()) thread_.join();
  if (maint_.joinable()) maint_.join();
}

}  // namespace gl::server
