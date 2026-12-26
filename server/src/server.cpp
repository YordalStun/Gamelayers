// The friend server's own state: setup, people, storage rules, sign-in checks
// and starting and stopping. The HTTPS calls are in routes.cpp, join.cpp and admin.cpp.
#include "impl.h"
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include "gl/log.h"
#include "gl/version.h"
#include "sysinfo.h"

namespace gl::server {

namespace {
bool write_private(const fs::path& p, const std::string& text) {
  if (!atomic_write(p, text)) return false;
#ifndef _WIN32
  std::error_code ec;
  fs::permissions(p, fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
  return true;
}
std::string month_now() { return utc_iso(now_ms()).substr(0, 7); }
}  // namespace

FriendServer::FriendServer(Options o) : opt_(std::move(o)), impl_(std::make_unique<Impl>()) {}
FriendServer::~FriendServer() { stop(); }

bool FriendServer::is_set_up(const fs::path& dir) { return fs::exists(dir / "ca.pem") && fs::exists(dir / "ca.key"); }

std::optional<InitResult> FriendServer::init(const fs::path& dir, const std::vector<std::string>& hosts, int port,
                                             std::string* err) {
  auto fail = [&](const std::string& m) { if (err) *err = m; return std::nullopt; };
  std::error_code ec;
  fs::create_directories(dir / "media", ec);
  if (fs::exists(dir / "ca.pem")) return fail("already set up: " + (dir / "ca.pem").string());
  std::vector<std::string> h = hosts.empty() ? std::vector<std::string>{lan_address(), "localhost", "127.0.0.1"} : hosts;
  auto ca = crypto::make_ca("Lobby Tapes server CA", 3650);
  if (!ca) return fail("could not create the certificate authority");
  auto srv = crypto::make_server_cert(*ca, h, 825);
  if (!srv) return fail("could not create certificates");
  InitResult r;
  r.server_url = Invite{h[0], port, "", ""}.url();
  // ca.pem goes last: its presence means setup is complete.
  if (!write_private(dir / "ca.key", ca->key_pem) || !write_private(dir / "server.key", srv->key_pem) ||
      !atomic_write(dir / "server.pem", srv->cert_pem) || !atomic_write(dir / "server_url.txt", r.server_url))
    return fail("could not write files in " + dir.string());
  try {
    db::Db d((dir / "gamelayers.db").string());
    db::migrate(d);
    d.set_setting("server_url", r.server_url);
    d.set_setting("server_hosts", json(h).dump());
  } catch (const std::exception& e) {
    return fail(e.what());
  }
  if (!atomic_write(dir / "ca.pem", ca->cert_pem)) return fail("could not write files in " + dir.string());
  return r;
}

bool FriendServer::open(std::string* err) {
  try {
    auto key = read_file(opt_.data_dir / "ca.key");
    auto pem = read_file(opt_.data_dir / "ca.pem");
    if (!key || !pem) { if (err) *err = "not set up yet: run with --init first"; return false; }
    impl_->ca = {*key, *pem};
    impl_->ca_tag = authority_tag(crypto::cert_fingerprint_pem(*pem));
    std::error_code ec;
    fs::create_directories(opt_.data_dir / "media", ec);
    impl_->db = std::make_unique<db::Db>((opt_.data_dir / "gamelayers.db").string());
    db::migrate(*impl_->db);
    auto& d = *impl_->db;
    impl_->server_url = d.get_setting("server_url").value_or("");
    impl_->set = RunSettings::from_options(opt_);
    if (auto j = json::parse(d.get_setting("config").value_or("{}"), nullptr, false); j.is_object()) impl_->set.apply(j, nullptr);
    impl_->in.set_mbps(impl_->set.in_mbps);
    impl_->out.set_mbps(impl_->set.out_mbps);
    impl_->rev = now_ms();

    // The server's own certificate lasts about two years: make the next one in good time.
    auto cert = read_file(opt_.data_dir / "server.pem");
    if (cert && crypto::cert_not_after_unix(*cert).value_or(0) * 1000 < now_ms() + 30 * 86400000LL) {
      std::vector<std::string> h{crypto::cert_common_name(*cert)};
      if (auto j = json::parse(d.get_setting("server_hosts").value_or("[]"), nullptr, false); j.is_array() && !j.empty()) h = j.get<std::vector<std::string>>();
      if (auto fresh = crypto::make_server_cert(impl_->ca, h, 825)) {
        write_private(opt_.data_dir / "server.key", fresh->key_pem);
        atomic_write(opt_.data_dir / "server.pem", fresh->cert_pem);
        log_info("renewed the server certificate");
      }
    }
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
void FriendServer::changed() { ++impl_->rev; }

// ---------------------------------------------------------------- settings and invites

RunSettings FriendServer::settings() {
  std::lock_guard lk(impl_->set_mu);
  return impl_->set;
}

bool FriendServer::change_settings(const json& j, std::string* err, const std::string& who) {
  RunSettings n;
  {
    std::lock_guard lk(impl_->set_mu);
    n = impl_->set;
    const RunSettings was = n;
    if (!n.apply(j, err)) return false;
    n.lan_since_ms = n.lan_mode && !was.lan_mode ? now_ms() : was.lan_since_ms;  // the server's to say
    impl_->set = n;
  }
  impl_->db->set_setting("config", n.to_json().dump());
  impl_->in.set_mbps(n.in_mbps);
  impl_->out.set_mbps(n.out_mbps);
  if (!who.empty()) {
    std::string what;
    for (auto& [k, v] : j.items())  // not the clock: the owner's app keeps that right by itself
      if (const auto one = setting_label(k, n); !one.empty()) what += (what.empty() ? "" : ", ") + one;
    if (!what.empty()) audit(who, what);
  }
  apply_lan_mode();
  if (impl_->encoder) impl_->encoder->wake();
  impl_->maint_cv.notify_all();
  changed();
  return true;
}

void FriendServer::apply_lan_mode() {
  if (!running_ || port_ <= 0) return;
  std::lock_guard lk(impl_->lan_mu);
  const bool want = settings().lan_mode;
  if (want == impl_->lan.running()) return;
  if (want) impl_->lan.start(impl_->ca_tag, port_);
  else impl_->lan.stop();
}

bool FriendServer::on_lan(const httplib::Request& req, const json& body) {
  return yes(body, "lan") && from_nearby(req) && settings().lan_mode;
}

std::string FriendServer::address() {
  if (auto a = settings().public_address; !a.empty()) return a;
  auto a = parse_address(impl_->server_url);
  if (!a) return "localhost";
  if (port_ > 0) a->port = port_;  // the port it is really on
  return format_address(*a);
}

std::string FriendServer::invite_line(const std::string& code) {
  auto a = parse_address(address()).value_or(Address{"localhost", 8443});
  return format_invite({a.host, a.port, code, impl_->ca_tag});
}

std::vector<std::pair<std::string, std::string>> FriendServer::invite_lines() {
  auto& d = *impl_->db;
  std::vector<std::pair<std::string, std::string>> out;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT name,invite_code FROM groups ORDER BY id");
  while (s.step()) out.push_back({s.str(0), invite_line(s.str(1))});
  return out;
}

bool FriendServer::has_owner() {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT 1 FROM users WHERE is_admin=1 LIMIT 1");
  return s.step();
}

std::string FriendServer::new_code(const std::string& kind, int64_t user_id, int64_t valid_ms) {
  const std::string c = tidy_code(crypto::random_code(10, kCodeAlphabet));
  // Only a hash is kept: nobody can read a code back out of the server's files.
  impl_->db->run("INSERT INTO codes(code_hash,kind,user_id,expires_ms,created_ms) VALUES(?,?,?,?,?)",
                 {crypto::sha256_hex(c), kind, user_id, now_ms() + valid_ms, now_ms()});
  return c;
}

std::optional<std::string> FriendServer::setup_line(std::string* err) {
  if (has_owner()) {
    if (err) *err = "this server already has an owner. For a new PC run --new-device NAME";
    return std::nullopt;
  }
  impl_->db->run("DELETE FROM codes WHERE kind='setup'");
  return invite_line(new_code("setup", 0, 24 * 3600'000LL));
}

std::optional<std::string> FriendServer::device_line(const std::string& username, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  int64_t uid = 0;
  {
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT id FROM users WHERE username=?");
    s.bind(1, username);
    if (!s.step()) { if (err) *err = "no such user"; return std::nullopt; }
    uid = s.i64(0);
  }
  d.run("DELETE FROM codes WHERE kind='device' AND user_id=?", {uid});
  auto line = invite_line(new_code("device", uid, 24 * 3600'000LL));
  audit(who, "made a new-PC code for " + username);
  return line;
}

// ---------------------------------------------------------------- people

std::optional<std::string> FriendServer::create_group(const std::string& raw, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  const std::string name = trim(raw);
  if (name.empty() || name.size() > 40) { if (err) *err = "crew names are 1-40 characters"; return std::nullopt; }
  std::string code = tidy_code(crypto::random_code(10, kCodeAlphabet));
  try {
    d.run("INSERT INTO groups(name,invite_code,created_ms) VALUES(?,?,?)", {name, code, now_ms()});
  } catch (const std::exception&) {
    if (err) *err = "a crew with that name already exists";
    return std::nullopt;
  }
  audit(who, "created crew " + name);
  return code;
}

std::optional<NewUser> FriendServer::issue_device(const std::string& username, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT id, role, username FROM users WHERE username=?");
  s.bind(1, username);
  if (!s.step()) { if (err) *err = "no such user"; return std::nullopt; }
  const int64_t uid = s.i64(0);
  const std::string role = s.str(1), name = s.str(2);
  auto dev = crypto::make_client_cert(impl_->ca, name, role, 365);  // decided: 1-year friend certificate
  if (!dev) { if (err) *err = "could not create the device certificate"; return std::nullopt; }
  NewUser nu;
  nu.username = name;
  nu.device = *dev;
  nu.fingerprint = crypto::cert_fingerprint_pem(dev->cert_pem);
  auto exp = crypto::cert_not_after_unix(dev->cert_pem).value_or(0) * 1000;
  std::string pw = crypto::random_code(16, kCodeAlphabet);
  auto p12 = crypto::make_pkcs12(*dev, impl_->ca.cert_pem, "Lobby Tapes " + name, pw);
  if (!p12) { if (err) *err = "could not bundle the certificate"; return std::nullopt; }
  d.run("INSERT INTO devices(user_id,fingerprint,expires_ms,created_ms) VALUES(?,?,?,?)", {uid, nu.fingerprint, exp, now_ms()});
  const auto at = parse_address(address()).value_or(Address{"localhost", 8443});
  json setup = {{"type", "gamelayers-setup"}, {"schema", 1}, {"role", role}, {"username", name},
                {"server_url", Invite{at.host, at.port, "", ""}.url()}, {"ca_pem", impl_->ca.cert_pem},
                {"p12_base64", crypto::base64(*p12)}, {"p12_password", pw}, {"server_build", this_build().build}};
  nu.setup_json = setup.dump(2);
  audit(who, "added a PC for " + name);
  return nu;
}

int64_t FriendServer::caps_total(const std::string& except) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT COALESCE(SUM(weekly_cap_bytes),0) FROM users WHERE username<>?");
  s.bind(1, except);
  s.step();
  return s.i64(0);
}

bool FriendServer::name_taken(int64_t gid, const std::string& name, int64_t except) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT 1 FROM users WHERE group_id=? AND id<>? AND display_name=? COLLATE NOCASE");
  s.bind(1, gid).bind(2, except).bind(3, name);
  return s.step();
}

std::optional<NewUser> FriendServer::add_user(const std::string& username, const std::string& group,
                                              const std::string& role, int64_t cap, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  if (!valid_username(username)) { if (err) *err = "user names are 2-32 letters, digits, '.', '-' or '_'"; return std::nullopt; }
  if (role != "member" && role != "owner") { if (err) *err = "role must be member or owner"; return std::nullopt; }
  const auto set = settings();
  if (cap <= 0) cap = set.member_cap;
  int64_t gid = 0;
  {
    std::lock_guard lk(d.mutex());
    Stmt g(d.raw(), "SELECT id FROM groups WHERE name=?");
    g.bind(1, group);
    if (!g.step()) { if (err) *err = "no such crew: " + group; return std::nullopt; }
    gid = g.i64(0);
  }
  if (const int64_t total = caps_total() + cap; total > set.multicam_share()) {
    if (err) *err = std::format("weekly shares would total {} but only {} is set aside for shared games", size_text(total), size_text(set.multicam_share()));
    return std::nullopt;
  }
  std::string pw = crypto::random_code(12, kCodeAlphabet);
  try {
    d.run("INSERT INTO users(username,display_name,pass_hash,role,is_admin,group_id,weekly_cap_bytes,created_ms) VALUES(?,?,?,?,?,?,?,?)",
          {username, username, crypto::hash_password(pw, opt_.pbkdf2_iterations), role, static_cast<int64_t>(role == "owner" && !has_owner()), gid, cap, now_ms()});
  } catch (const std::exception&) {
    if (err) *err = "that user name is taken";
    return std::nullopt;
  }
  if (role == "owner") d.run("UPDATE groups SET owner_id=(SELECT id FROM users WHERE username=?) WHERE id=?", {username, gid});
  audit(who, std::format("added {} to {} as {}", username, group, role));
  auto nu = issue_device(username, err, who);
  if (!nu) return std::nullopt;
  nu->temp_password = pw;
  changed();
  return nu;
}

bool FriendServer::make_owner(const std::string& username, std::string* err) {
  auto& d = *impl_->db;
  if (d.run("UPDATE users SET is_admin=1, role='owner' WHERE username=?", {username}) == 0) { if (err) *err = "no such user"; return false; }
  d.run("UPDATE groups SET owner_id=(SELECT id FROM users WHERE username=?) WHERE id=(SELECT group_id FROM users WHERE username=?)", {username, username});
  audit("console", "made " + username + " the owner");
  return true;
}

std::optional<std::string> FriendServer::reset_password(const std::string& username, std::string* err, const std::string& who) {
  std::string pw = crypto::random_code(12, kCodeAlphabet);
  if (impl_->db->run("UPDATE users SET pass_hash=?, must_change_password=1 WHERE username=?",
                     {crypto::hash_password(pw, opt_.pbkdf2_iterations), username}) == 0) {
    if (err) *err = "no such user";
    return std::nullopt;
  }
  impl_->db->run("DELETE FROM tokens WHERE user_id=(SELECT id FROM users WHERE username=?)", {username});
  audit(who, "reset the password of " + username);
  return pw;
}

bool FriendServer::set_weekly_cap(const std::string& username, int64_t bytes, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  const int64_t share = settings().multicam_share();
  if (bytes <= 0 || caps_total(username) + bytes > share) {
    if (err) *err = std::format("everyone's weekly shares together can be at most {}", size_text(share));
    return false;
  }
  if (d.run("UPDATE users SET weekly_cap_bytes=? WHERE username=?", {bytes, username}) == 0) { if (err) *err = "no such user"; return false; }
  audit(who, std::format("set the weekly share of {} to {}", username, size_text(bytes)));
  return true;
}

bool FriendServer::set_display_name(const std::string& username, const std::string& raw, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  const std::string name = tidy_display_name(raw, err);
  if (name.empty()) return false;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT id,COALESCE(group_id,0),display_name FROM users WHERE username=?");
  s.bind(1, username);
  if (!s.step()) { if (err) *err = "no such user"; return false; }
  if (s.str(2) == name) return true;
  if (name_taken(s.i64(1), name, s.i64(0))) { if (err) *err = "someone in the crew already uses that name"; return false; }
  d.run("UPDATE users SET display_name=? WHERE id=?", {name, s.i64(0)});
  audit(who, std::format("changed the crew name of {} from {} to {}", username, s.str(2), name));
  changed();
  return true;
}

bool FriendServer::remove_user(const std::string& username, std::string* err, const std::string& who) {
  auto& d = *impl_->db;
  std::vector<std::string> files;
  {
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT id,is_admin FROM users WHERE username=?");
    s.bind(1, username);
    if (!s.step()) { if (err) *err = "no such user"; return false; }
    const int64_t uid = s.i64(0);
    if (s.i64(1)) { if (err) *err = "the owner can't be removed"; return false; }
    // What was stored in LAN Mode stays until the owner deletes it: it goes on under the owner, with this person's name on it.
    d.run("UPDATE uploads SET from_name=CASE WHEN from_name='' THEN (SELECT display_name FROM users WHERE id=?) ELSE from_name END, "
          "user_id=(SELECT id FROM users WHERE is_admin=1 ORDER BY id LIMIT 1) WHERE user_id=? AND lan=1 AND status='ready' AND EXISTS(SELECT 1 FROM users WHERE is_admin=1)", {uid, uid});
    Stmt f(d.raw(), "SELECT id FROM uploads WHERE user_id=? AND status<>'deleted'");
    f.bind(1, uid);
    while (f.step()) files.push_back(f.str(0));
    d.run("DELETE FROM tokens WHERE user_id=?", {uid});
    d.run("DELETE FROM codes WHERE user_id=? AND kind='device'", {uid});
    d.run("DELETE FROM requests WHERE requester_id=? OR owner_id=?", {uid, uid});
    d.run("DELETE FROM users WHERE id=?", {uid});  // devices, presence and uploads go with it
  }
  std::error_code ec;
  for (auto& id : files) fs::remove(media_path(id), ec);
  audit(who, "removed " + username);
  changed();
  return true;
}

bool FriendServer::revoke_device(const std::string& fp, std::string* err, const std::string& who) {
  if (impl_->db->run("UPDATE devices SET revoked=1 WHERE fingerprint=?", {fp}) == 0) { if (err) *err = "no such PC"; return false; }
  impl_->db->run("DELETE FROM tokens WHERE fingerprint=?", {fp});
  audit(who, "blocked PC " + fp.substr(0, 12));
  return true;
}

// ---------------------------------------------------------------- storage

int64_t FriendServer::stored_bytes(const std::string& where, const std::vector<std::string>& args) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT COALESCE(SUM(bytes_received),0) FROM uploads WHERE status<>'deleted'" + (where.empty() ? "" : " AND " + where));
  for (size_t i = 0; i < args.size(); ++i) s.bind(static_cast<int>(i + 1), args[i]);
  s.step();
  return s.i64(0);
}

void FriendServer::delete_upload(const std::string& id, const std::string& why) {
  auto& d = *impl_->db;
  std::error_code ec;
  fs::remove(media_path(id), ec);
  std::lock_guard lk(d.mutex());
  d.run("UPDATE uploads SET status='deleted' WHERE id=?", {id});
  // A clip that never reached its asker can be sent again; one that did is simply over.
  d.run("UPDATE requests SET status='pending', upload_id=NULL, updated_ms=? WHERE upload_id=? AND status IN ('uploading','awaiting_owner')", {now_ms(), id});
  d.run("UPDATE requests SET status='expired', updated_ms=? WHERE upload_id=? AND status='approved'", {now_ms(), id});
  log_info("deleted upload {} ({})", id, why);
  changed();
}

json FriendServer::status() {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  auto count = [&](const char* sql) { Stmt s(d.raw(), sql); s.step(); return s.i64(0); };
  const auto set = settings();
  int64_t multicam = stored_bytes("lan=0 AND kind='multicam'");
  int64_t full = stored_bytes("lan=0 AND kind<>'multicam'");
  return {{"build", build_to_json(this_build())},
          {"users", count("SELECT COUNT(*) FROM users")},
          {"groups", count("SELECT COUNT(*) FROM groups")},
          {"media", {{"cap_bytes", set.media_cap}, {"used_bytes", multicam + full},
                     {"multicam_bytes", multicam}, {"multicam_share_bytes", set.multicam_share()},
                     {"full_bytes", full}, {"full_reserve_bytes", set.full_reserve},
                     {"lan_bytes", stored_bytes("lan=1")}, {"lan_files", count("SELECT COUNT(*) FROM uploads WHERE lan=1 AND status='ready'")}}},
          {"lan_mode", set.lan_mode},
          {"retention_days", set.retention_days},
          {"address", address()},
          {"has_owner", has_owner()}};
}

json FriendServer::list_users() {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  json out = json::array();
  const int64_t now = now_ms();
  Stmt s(d.raw(), "SELECT u.id,u.username,u.role,COALESCE(g.name,''),u.weekly_cap_bytes,u.display_name,u.is_admin,u.must_change_password,"
                  "COALESCE(p.state,'offline'),COALESCE(p.game_name,''),COALESCE(p.updated_ms,0),COALESCE(p.client_build,0),COALESCE(u.group_id,0),u.created_ms "
                  "FROM users u LEFT JOIN groups g ON g.id=u.group_id LEFT JOIN presence p ON p.user_id=u.id ORDER BY u.is_admin DESC, u.display_name COLLATE NOCASE");
  while (s.step()) {
    json devs = json::array();
    Stmt dv(d.raw(), "SELECT fingerprint,revoked,expires_ms,COALESCE(machine_id,''),created_ms FROM devices WHERE user_id=? ORDER BY created_ms");
    dv.bind(1, s.i64(0));
    while (dv.step())
      devs.push_back({{"fingerprint", dv.str(0)}, {"revoked", dv.i64(1) != 0}, {"expires_utc", utc_iso(dv.i64(2))},
                      {"bound", !dv.str(3).empty()}, {"added_utc", utc_iso(dv.i64(4))}});
    const bool fresh = now - s.i64(10) < opt_.presence_fresh_ms;
    out.push_back({{"username", s.str(1)}, {"name", s.str(5)}, {"role", s.str(2)}, {"group", s.str(3)}, {"group_id", s.i64(12)},
                   {"is_admin", s.i64(6) != 0}, {"temp_password", s.i64(7) != 0},
                   {"weekly_cap_bytes", s.i64(4)}, {"used_bytes", stored_bytes("lan=0 AND kind='multicam' AND user_id=?", {std::to_string(s.i64(0))})},
                   {"state", fresh ? s.str(8) : "offline"}, {"game", fresh ? s.str(9) : ""},
                   {"last_seen_utc", s.i64(10) ? utc_iso(s.i64(10)) : ""}, {"client_build", s.i64(11)}, {"joined_utc", utc_iso(s.i64(13))}, {"devices", devs}});
  }
  return out;
}

void FriendServer::count_traffic() {
  auto [in, out] = impl_->transfers.take_totals();
  if (!in && !out) return;
  impl_->db->run("INSERT INTO traffic(month,in_bytes,out_bytes) VALUES(?,?,?) ON CONFLICT(month) DO UPDATE SET in_bytes=in_bytes+excluded.in_bytes, out_bytes=out_bytes+excluded.out_bytes",
                 {month_now(), in, out});
}

void FriendServer::maintenance() {
  auto& d = *impl_->db;
  const auto set = settings();
  int64_t now = now_ms();
  count_traffic();
  d.run("DELETE FROM tokens WHERE expires_ms<?", {now});
  d.run("DELETE FROM codes WHERE expires_ms<?", {now});
  d.run("DELETE FROM lockouts WHERE until_ms<?", {now});
  d.run("DELETE FROM audit WHERE ts_ms<?", {now - 90 * 86400000LL});
  // Asked for, but never answered while the friend still had the recording.
  d.run("UPDATE requests SET status='expired', updated_ms=? WHERE status='pending' AND created_ms<?", {now, now - 14 * 86400000LL});
  d.run("DELETE FROM requests WHERE status NOT IN ('pending','uploading','awaiting_owner') AND created_ms<?", {now - 30 * 86400000LL});
  std::vector<std::pair<std::string, std::string>> doomed;  // id, why
  {
    std::lock_guard lk(d.mutex());
    // Retention: 7 days for all shared media, unless the owner chose otherwise.
    // What came in through LAN Mode stays until the owner deletes it by hand.
    Stmt old(d.raw(), "SELECT id FROM uploads WHERE lan=0 AND status<>'deleted' AND created_ms<?");
    old.bind(1, now - static_cast<int64_t>(set.retention_days) * 86400000LL);
    while (old.step()) doomed.push_back({old.str(0), "retention"});
    // Uploads that stalled for a day; in LAN Mode for two weeks, because those are big and a PC may be off for a while.
    Stmt stale(d.raw(), "SELECT id FROM uploads WHERE status='uploading' AND ((lan=0 AND created_ms<?) OR created_ms<?)");
    stale.bind(1, now - 86400000LL).bind(2, now - 14 * 86400000LL);
    while (stale.step()) doomed.push_back({stale.str(0), "upload never finished"});
  }
  for (auto& [id, why] : doomed) delete_upload(id, why);
  // Full-quality reserve, then the whole media cap: oldest first.
  auto trim = [&](const char* where, int64_t limit) {
    while (stored_bytes(where) > limit) {
      std::string id;
      {
        std::lock_guard lk(d.mutex());
        Stmt s(d.raw(), std::string("SELECT id FROM uploads WHERE status<>'deleted'") + (*where ? std::string(" AND ") + where : "") + " ORDER BY created_ms LIMIT 1");
        if (!s.step()) break;
        id = s.str(0);
      }
      delete_upload(id, "over cap");
    }
  };
  trim("lan=0 AND kind<>'multicam'", set.full_reserve);
  trim("lan=0", set.media_cap);
  d.run("DELETE FROM played WHERE created_ms<?", {now - 400 * 86400000LL});
  d.run("DELETE FROM uploads WHERE status='deleted' AND created_ms<? AND id NOT IN (SELECT upload_id FROM requests WHERE upload_id IS NOT NULL)", {now - 30 * 86400000LL});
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

bool FriendServer::locked_out(const std::string& src) {
  auto& d = *impl_->db;
  std::lock_guard lk(d.mutex());
  Stmt s(d.raw(), "SELECT failures, until_ms FROM lockouts WHERE source=?");
  s.bind(1, src);
  return s.step() && s.i64(0) >= 5 && s.i64(1) > now_ms();
}
void FriendServer::note_failure(const std::string& src) {
  // Five wrong tries within 15 minutes of each other. Older ones don't count.
  impl_->db->run("INSERT INTO lockouts(source,failures,until_ms) VALUES(?,1,?) ON CONFLICT(source) DO UPDATE SET "
                 "failures=CASE WHEN until_ms<? THEN 1 ELSE failures+1 END, until_ms=excluded.until_ms",
                 {src, now_ms() + 15 * 60 * 1000, now_ms()});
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
  Stmt s(d.raw(), "SELECT t.user_id, t.fingerprint, t.expires_ms FROM tokens t WHERE t.token=?");
  s.bind(1, crypto::sha256_hex(token));
  if (!s.step() || s.i64(2) < now_ms() || s.str(1) != fp) { error(res, 401, "session expired, sign in again"); return std::nullopt; }
  Caller c;
  c.fingerprint = fp;
  c.user_id = s.i64(0);
  Stmt u(d.raw(), "SELECT u.username,u.role,COALESCE(u.group_id,0),u.is_admin,u.display_name,u.must_change_password FROM users u JOIN devices dv ON dv.user_id=u.id WHERE u.id=? AND dv.fingerprint=? AND dv.revoked=0");
  u.bind(1, c.user_id).bind(2, fp);
  if (!u.step()) { error(res, 401, "this device has been revoked"); return std::nullopt; }
  c.username = u.str(0); c.role = u.str(1); c.group_id = u.i64(2); c.admin = u.i64(3) != 0; c.name = u.str(4);
  impl_->gate->known(req.remote_addr, now_ms());
  if (admin && !c.admin) { error(res, 403, "only the owner can do this"); return std::nullopt; }
  if (admin && u.i64(5)) { error(res, 403, "choose your own password first"); return std::nullopt; }
  return c;
}

// ---------------------------------------------------------------- lifecycle

void FriendServer::start_encoder() {
  if (impl_->encoder) return;
  EncodeHost h;
  h.settings = [this] { return settings(); };
  h.load = [this](const std::string& k) { return impl_->db->get_setting(k); };
  h.save = [this](const std::string& k, const std::string& v) { impl_->db->set_setting(k, v); };
  h.waiting = [this] {
    std::vector<EncodeHost::Job> out;
    auto& d = *impl_->db;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT up.id,u.display_name,up.game_name,up.game_id,up.bytes_received,up.duration_ms FROM uploads up JOIN users u ON u.id=up.user_id "
                    "WHERE up.status='ready' AND up.lan=0 AND up.kind='multicam' AND up.encode_state='' ORDER BY up.created_ms");
    while (s.step()) {
      const std::string game = s.str(2).empty() ? s.str(3) : s.str(2);
      out.push_back({s.str(0), s.str(1) + (game.empty() ? "" : " \u00b7 " + game), media_path(s.str(0)), s.i64(4), static_cast<double>(s.i64(5)) / 1000});
    }
    return out;
  };
  h.hold = [this]() -> std::string {
    if (impl_->transfers.any(Transfers::In)) return "a friend is sending a video";
    if (settings().encode_wait_games) {
      auto& d = *impl_->db;
      std::lock_guard lk(d.mutex());
      Stmt s(d.raw(), "SELECT 1 FROM presence WHERE state='in_game' AND updated_ms>? LIMIT 1");
      s.bind(1, now_ms() - opt_.presence_fresh_ms);
      if (s.step()) return "someone in the crew is in a game";
    }
    return {};
  };
  h.still_there = [this](const std::string& id) {
    auto& d = *impl_->db;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT 1 FROM uploads WHERE id=? AND status='ready'");
    s.bind(1, id);
    return s.step();
  };
  h.replace = [this](const std::string& id, const fs::path& made, int64_t bytes, const std::string& note) {
    if (impl_->transfers.touching(id)) return false;
    auto& d = *impl_->db;
    std::lock_guard lk(d.mutex());
    std::error_code ec;
    fs::rename(made, media_path(id), ec);
    if (ec) return false;
    d.run("UPDATE uploads SET orig_bytes=CASE WHEN orig_bytes=0 THEN bytes_received ELSE orig_bytes END, bytes_received=?, bytes_expected=?, encode_state='done', encode_note=?, encoded_ms=? WHERE id=?",
          {bytes, bytes, note, now_ms(), id});
    changed();
    return true;
  };
  h.mark = [this](const std::string& id, const std::string& state, const std::string& note) {
    impl_->db->run("UPDATE uploads SET encode_state=?, encode_note=?, encoded_ms=? WHERE id=?", {state, note, now_ms(), id});
  };
  impl_->encoder = std::make_unique<Encoder>(std::move(h), opt_.data_dir / "encoding");
}

void FriendServer::start_updater() {
  if (opt_.program_home.empty()) return;
  UpdateHost h;
  h.by_itself = [this] { return settings().auto_update; };
  h.hold = [this]() -> std::string {
    if (settings().lan_mode) return "LAN Mode is on";
    if (impl_->transfers.any(Transfers::In) || impl_->transfers.any(Transfers::Out)) return "a video is on its way";
    auto& d = *impl_->db;
    std::lock_guard lk(d.mutex());
    Stmt s(d.raw(), "SELECT 1 FROM presence WHERE state='in_game' AND updated_ms>? LIMIT 1");
    s.bind(1, now_ms() - opt_.presence_fresh_ms);
    if (s.step()) return "someone in the crew is in a game";
    if (!impl_->encoder->status().value("current", "").empty()) return "a video is being made smaller";
    return {};
  };
  h.log = [this](const std::string& who, const std::string& what) { audit(who, what); };
  h.restart = [this] { next_version_ = true; };
  impl_->updater = std::make_unique<Updater>(std::move(h), opt_.program_home, opt_.data_dir, opt_.build ? opt_.build : this_build().build);
  impl_->updater->start();
}

json FriendServer::encoder_test() {
  start_encoder();
  if (!impl_->encoder->tools().ready()) return {{"error", "ffmpeg and ffprobe weren't found next to gl_server or on PATH"}};
  return impl_->encoder->run_test();
}

bool FriendServer::start(std::string* err) {
  if (!impl_->db && !open(err)) return false;
  const auto cert = (opt_.data_dir / "server.pem").string(), key = (opt_.data_dir / "server.key").string(), ca = ca_path().string();
  impl_->http = std::make_unique<httplib::SSLServer>([&](SSL_CTX& ctx) {
    SSL_CTX_set_min_proto_version(&ctx, TLS1_2_VERSION);
    // No resumed sessions: a PC that just joined must be able to come straight
    // back with its new certificate instead of its earlier anonymous session.
    SSL_CTX_set_options(&ctx, SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION | SSL_OP_NO_TICKET);
    SSL_CTX_set_num_tickets(&ctx, 0);
    SSL_CTX_set_session_cache_mode(&ctx, SSL_SESS_CACHE_OFF);
    if (SSL_CTX_use_certificate_chain_file(&ctx, cert.c_str()) != 1 || SSL_CTX_use_PrivateKey_file(&ctx, key.c_str(), SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(&ctx) != 1 || SSL_CTX_load_verify_locations(&ctx, ca.c_str(), nullptr) != 1)
      return false;
    // A certificate is asked for, and one from anywhere else is refused here.
    // PCs without one get through to the join door and nothing more: see join.cpp.
    SSL_CTX_set_verify(&ctx, SSL_VERIFY_PEER, nullptr);
    return true;
  });
  if (!impl_->http->is_valid()) { if (err) *err = "TLS setup failed: check server.pem, server.key and ca.pem"; return false; }
  impl_->http->new_task_queue = [] { return new httplib::ThreadPool(32); };  // slow transfers hold one each
  impl_->http->set_tcp_nodelay(true);
  impl_->gate = std::make_unique<Gate>(opt_.gate_local_too);
  impl_->http->on_accept = [this](socket_t s) {
    std::string ip;
    int port = 0;
    httplib::detail::get_remote_ip_and_port(s, ip, port);
    return impl_->gate->enter(ip, now_ms());
  };
  impl_->http->on_disconnect = [this](int64_t ticket) { impl_->gate->leave(ticket); };
  impl_->started_ms = now_ms();
  start_encoder();
  join_routes();
  routes();
  admin_routes();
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
  if (port_ <= 0) {
    port_ = 0;
    if (err) *err = std::format("cannot listen on {}:{}. Is another copy already running?", opt_.bind, opt_.port);
    return false;
  }
  running_ = true;
  thread_ = std::thread([this] { impl_->http->listen_after_bind(); });
  maint_ = std::thread([this] {
    std::unique_lock lk(impl_->maint_mu);
    for (int n = 0; running_; ++n) {
      lk.unlock();
      try {
        if (n % 10 == 0) maintenance();
        else count_traffic();
        // The owner sees who was blocked in the log. A flood from everywhere is one line.
        const auto blocked = impl_->gate->new_blocks();
        if (blocked.size() > 3) audit("server", std::format("blocked {} addresses that kept knocking", blocked.size()));
        else for (auto& ip : blocked) audit("server", "blocked " + ip + ", which kept knocking");
      } catch (const std::exception& e) { log_error("maintenance: {}", e.what()); }
      lk.lock();
      if (!running_) break;
      if (impl_->maint_cv.wait_for(lk, std::chrono::minutes(1)) == std::cv_status::no_timeout) n = -1;  // settings changed: apply them now
    }
  });
  impl_->encoder->start();
  impl_->http->wait_until_ready();
  apply_lan_mode();
  start_updater();
  log_info("Lobby Tapes server {} listening on {}:{}", version_full(), opt_.bind, port_);
  return true;
}

void FriendServer::stop() {
  if (!running_.exchange(false)) return;
  if (impl_->updater) impl_->updater->stop();
  { std::lock_guard lk(impl_->lan_mu); impl_->lan.stop(); }
  if (impl_->encoder) impl_->encoder->stop();
  if (impl_->http) impl_->http->stop();
  { std::lock_guard lk(impl_->maint_mu); }
  impl_->maint_cv.notify_all();
  if (thread_.joinable()) thread_.join();
  if (maint_.joinable()) maint_.join();
  try { count_traffic(); } catch (...) {}
}

}  // namespace gl::server
