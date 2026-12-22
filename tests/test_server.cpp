#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include "testing.h"
#include <httplib/httplib.h>
#include "crypto.h"
#include "gl/version.h"
#include "server.h"

using namespace gl;
using namespace gl::server;
using nlohmann::json;

namespace {
struct Env {
  fs::path dir;
  std::unique_ptr<FriendServer> srv;
  Env() {
    dir = fs::temp_directory_path() / ("gl_srv_" + random_hex(4));
    std::string err;
    auto r = FriendServer::init(dir, {"localhost", "127.0.0.1"}, 0, &err);
    CHECK(r.has_value());
    Options o;
    o.data_dir = dir;
    o.port = 0;
    o.bind = "127.0.0.1";
    o.pbkdf2_iterations = 1000;  // fast for tests
    srv = std::make_unique<FriendServer>(o);
    CHECK(srv->start(&err));
    if (!err.empty()) std::printf("    start: %s\n", err.c_str());
  }
  ~Env() { srv->stop(); srv.reset(); std::error_code ec; fs::remove_all(dir, ec); }
};

struct Client {
  std::unique_ptr<httplib::SSLClient> c;
  std::string token;
  Client(Env& e, const crypto::KeyCert* kc) {
    if (kc) {
      auto base = e.dir / ("c_" + random_hex(3));
      atomic_write(base.string() + ".pem", kc->cert_pem);
      atomic_write(base.string() + ".key", kc->key_pem);
      c = std::make_unique<httplib::SSLClient>("localhost", e.srv->port(), base.string() + ".pem", base.string() + ".key");
    } else {
      c = std::make_unique<httplib::SSLClient>("localhost", e.srv->port());
    }
    c->set_ca_cert_path(e.srv->ca_path().string());
    c->enable_server_certificate_verification(true);
    c->set_connection_timeout(5);
  }
  httplib::Headers h() const { return token.empty() ? httplib::Headers{} : httplib::Headers{{"Authorization", "Bearer " + token}}; }
  bool quiet = false;  // connections expected to fail don't print
  httplib::Result report(httplib::Result r, const std::string& p) {
    if (!r && !quiet) {
      char buf[256] = "";
      if (r.ssl_openssl_error()) ERR_error_string_n(r.ssl_openssl_error(), buf, sizeof buf);
      std::printf("    %s: %s (ssl %d, openssl %s)\n", p.c_str(), httplib::to_string(r.error()).c_str(), r.ssl_error(), buf);
    }
    return r;
  }
  httplib::Result get(const std::string& p) { return report(c->Get(p, h()), p); }
  httplib::Result post(const std::string& p, const json& b) { return report(c->Post(p, h(), b.dump(), "application/json"), p); }
  httplib::Result put(const std::string& p, const std::string& body) { return report(c->Put(p, h(), body, "application/octet-stream"), p); }
  int login(const std::string& user, const std::string& pw, const std::string& machine = "pc-1") {
    auto r = post("/api/login", {{"username", user}, {"password", pw}, {"machine_id", machine}, {"client_build", this_build().build}});
    if (!r) return -1;
    if (r->status == 200) token = json::parse(r->body)["token"];
    return r->status;
  }
};

crypto::KeyCert admin_keycert(Env& e) {
  auto j = json::parse(*read_file(e.dir / "admin.gl-cert"));
  return {j["key_pem"], j["cert_pem"]};
}
}  // namespace

TEST("server: crypto helpers") {
  auto h = crypto::hash_password("hunter22", 1000);
  CHECK(crypto::verify_password("hunter22", h));
  CHECK(!crypto::verify_password("hunter23", h));
  CHECK(!crypto::verify_password("x", "garbage"));
  // RFC 6238 test vector (SHA1): secret "12345678901234567890", T=59 -> 94287082 (last 6 digits 287082)
  CHECK_EQ(crypto::totp("12345678901234567890", 59), std::string("287082"));
  CHECK(crypto::totp_verify("12345678901234567890", "287082", 59 + 30));
  CHECK(!crypto::totp_verify("12345678901234567890", "287082", 59 + 120));
  std::string bin = crypto::random_bytes(20);
  CHECK_EQ(*crypto::unbase32(crypto::base32(bin)), bin);
  CHECK_EQ(*crypto::unbase64(crypto::base64("hello!?")), std::string("hello!?"));
  auto ca = crypto::make_ca("t", 10);
  CHECK(ca.has_value());
  auto dev = crypto::make_client_cert(*ca, "sam", "member", 10);
  CHECK(dev.has_value());
  CHECK_EQ(crypto::cert_common_name(dev->cert_pem), std::string("sam"));
  CHECK(crypto::make_pkcs12(*dev, ca->cert_pem, "x", "pw").has_value());
  CHECK_EQ(crypto::cert_fingerprint_pem(dev->cert_pem).size(), size_t{64});
}

TEST("server: setup, sign-in, build sync, machine binding, lockout") {
  Env e;
  std::string err;
  auto code = e.srv->create_group("Crew", &err);
  CHECK(code.has_value());
  auto sam = e.srv->add_user("sam", "Crew", "owner", 0, &err);
  auto alex = e.srv->add_user("alex", "Crew", "member", 0, &err);
  CHECK(sam && alex);
  CHECK(!e.srv->add_user("sam", "Crew", "member", 0, &err));
  CHECK(!e.srv->add_user("x y", "Crew", "member", 0, &err));
  // Decided sizing: 5 friends x 9 GB = 45 GB. A sixth 9 GB cap must be refused.
  for (auto n : {"jamie", "kai", "riv"}) CHECK(e.srv->add_user(n, "Crew", "member", 0, &err).has_value());
  CHECK(!e.srv->add_user("extra", "Crew", "member", 0, &err));
  CHECK(err.find("45") != std::string::npos);

  Client nocert(e, nullptr);
  nocert.quiet = true;
  CHECK(!nocert.get("/api/version"));  // TLS refuses connections without a certificate

  Client s(e, &sam->device);
  auto v = s.get("/api/version");
  CHECK(v && v->status == 200);
  if (!v) return;  // nothing below can work without a connection
  CHECK_EQ(json::parse(v->body)["build"].get<int>(), this_build().build);
  CHECK_EQ(v->get_header_value("X-GL-Build"), std::to_string(this_build().build));

  CHECK_EQ(s.login("sam", "wrong"), 401);
  CHECK_EQ(s.login("alex", alex->temp_password), 401);  // alex's password with sam's certificate
  auto r = s.post("/api/login", {{"username", "sam"}, {"password", sam->temp_password}, {"machine_id", "pc-1"}, {"client_build", this_build().build}});
  CHECK(r && r->status == 200);
  auto body = json::parse(r->body);
  CHECK(body["must_change_password"].get<bool>());
  CHECK(body["build_match"].get<std::string>().find("In sync") == 0);
  s.token = body["token"];
  auto me = s.get("/api/me");
  CHECK(me && me->status == 200);
  auto mj = json::parse(me->body);
  CHECK_EQ(mj["group"].get<std::string>(), std::string("Crew"));
  CHECK_EQ(mj["weekly_cap_bytes"].get<int64_t>(), 9 * GB);
  CHECK_EQ(mj["invite_code"].get<std::string>(), *code);

  auto pw = s.post("/api/password", {{"old_password", sam->temp_password}, {"new_password", "a-better-pass"}});
  CHECK(pw && pw->status == 200);
  Client s2(e, &sam->device);
  CHECK_EQ(s2.login("sam", "a-better-pass", "pc-2"), 403);  // setup file already bound to pc-1
  CHECK_EQ(s2.login("sam", "a-better-pass", "pc-1"), 200);

  Client a(e, &alex->device);
  for (int i = 0; i < 4; ++i) CHECK_EQ(a.login("alex", "nope"), 401);
  CHECK_EQ(a.login("alex", "nope"), 401);
  CHECK_EQ(a.login("alex", alex->temp_password), 429);  // locked for 15 minutes
}

TEST("server: presence, multi-cam, resumable upload, streaming, weekly cap") {
  Env e;
  std::string err;
  e.srv->create_group("Crew", &err);
  auto sam = e.srv->add_user("sam", "Crew", "owner", 0, &err);
  auto alex = e.srv->add_user("alex", "Crew", "member", 0, &err);
  Client s(e, &sam->device), a(e, &alex->device);
  CHECK_EQ(s.login("sam", sam->temp_password), 200);
  CHECK_EQ(a.login("alex", alex->temp_password), 200);

  CHECK(s.post("/api/presence", {{"state", "in_game"}, {"game_id", "lol"}, {"match_key", "m1"}, {"client_build", this_build().build}})->status == 200);
  CHECK(a.post("/api/presence", {{"state", "in_game"}, {"game_id", "lol"}, {"match_key", "m1"}, {"client_build", this_build().build}})->status == 200);
  auto g = json::parse(s.get("/api/group")->body);
  CHECK_EQ(g["members"].size(), size_t{2});
  CHECK_EQ(g["multicam_live"].size(), size_t{1});
  CHECK_EQ(g["multicam_live"][0]["members"].size(), size_t{2});
  CHECK(g["members"][0]["build_matches"].get<bool>());
  CHECK(s.post("/api/presence", {{"state", "dancing"}})->status == 400);

  auto up = s.post("/api/uploads", {{"kind", "multicam"}, {"bytes", 10}, {"session_id", "2026-12-20_2114_lol"}, {"game_id", "lol"},
                                    {"match_key", "m1"}, {"duration_ms", 2530000}, {"tracks", {"mix", "mic", "game"}}});
  CHECK(up && up->status == 201);
  std::string id = json::parse(up->body)["id"];
  CHECK(s.put("/api/uploads/" + id + "?offset=0", "01234")->status == 200);
  auto again = s.put("/api/uploads/" + id + "?offset=0", "01234");  // resend after a dropped connection
  CHECK(again->status == 409);
  CHECK_EQ(json::parse(again->body)["offset"].get<int64_t>(), int64_t{5});
  CHECK(s.put("/api/uploads/" + id + "?offset=5", "0123456789")->status == 400);  // past declared size
  auto done = s.put("/api/uploads/" + id + "?offset=5", "56789");
  CHECK_EQ(json::parse(done->body)["status"].get<std::string>(), std::string("ready"));

  auto list = json::parse(a.get("/api/multicam?match_key=m1")->body);
  CHECK_EQ(list["videos"].size(), size_t{1});
  CHECK_EQ(list["videos"][0]["owner"].get<std::string>(), std::string("sam"));
  auto media = a.get("/api/uploads/" + id + "/media");
  CHECK(media && media->status == 200);
  CHECK_EQ(media->body, std::string("0123456789"));
  auto part = a.c->Get("/api/uploads/" + id + "/media", {{"Authorization", "Bearer " + a.token}, {"Range", "bytes=2-4"}});
  CHECK(part && part->status == 206);
  CHECK_EQ(part->body, std::string("234"));

  // Weekly cap: 25 bytes for this test. A second 20-byte copy pushes the oldest out unless told not to.
  CHECK(e.srv->set_weekly_cap("sam", 25, &err));
  auto u2 = s.post("/api/uploads", {{"kind", "multicam"}, {"bytes", 20}, {"session_id", "s2"}, {"free_oldest", false}});
  CHECK(u2->status == 409);
  auto u3 = s.post("/api/uploads", {{"kind", "multicam"}, {"bytes", 20}, {"session_id", "s2"}});
  CHECK(u3->status == 201);
  CHECK(a.get("/api/uploads/" + id + "/media")->status == 404 || a.get("/api/uploads/" + id + "/media")->status == 409);
  CHECK(s.post("/api/uploads", {{"kind", "multicam"}, {"bytes", 26}, {"session_id", "s3"}})->status == 413);
}

TEST("server: full-quality requests need owner consent") {
  Env e;
  std::string err;
  e.srv->create_group("Crew", &err);
  auto sam = e.srv->add_user("sam", "Crew", "owner", 0, &err);
  auto alex = e.srv->add_user("alex", "Crew", "member", 0, &err);
  Client s(e, &sam->device), a(e, &alex->device);
  s.login("sam", sam->temp_password);
  a.login("alex", alex->temp_password);

  auto rq = a.post("/api/requests", {{"owner", "sam"}, {"session_id", "x"}, {"range_start_ms", 1860000}, {"range_end_ms", 1980000}, {"est_bytes", 150000000}});
  CHECK(rq && rq->status == 201);
  int64_t rid = json::parse(rq->body)["id"];
  CHECK(a.post("/api/requests", {{"owner", "alex"}, {"range_start_ms", 0}, {"range_end_ms", 10}})->status == 400);
  auto all = json::parse(s.get("/api/requests")->body)["requests"];
  CHECK_EQ(all.size(), size_t{1});
  CHECK(all[0]["for_me"].get<bool>());
  CHECK(a.post("/api/uploads", {{"kind", "full"}, {"bytes", 4}, {"session_id", "x"}, {"request_id", rid}})->status == 403);

  auto up = s.post("/api/uploads", {{"kind", "full"}, {"bytes", 4}, {"session_id", "x"}, {"request_id", rid}});
  CHECK(up->status == 201);
  std::string id = json::parse(up->body)["id"];
  auto put = s.put("/api/uploads/" + id + "?offset=0", "FULL");
  CHECK_EQ(json::parse(put->body)["status"].get<std::string>(), std::string("awaiting_owner"));
  CHECK(a.get("/api/uploads/" + id + "/media")->status == 409);  // not before the owner confirms
  CHECK(a.post("/api/requests/" + std::to_string(rid) + "/decision", {{"approve", true}})->status == 404);  // only the owner decides
  CHECK(s.post("/api/requests/" + std::to_string(rid) + "/decision", {{"approve", true}})->status == 200);
  CHECK_EQ(a.get("/api/uploads/" + id + "/media")->body, std::string("FULL"));

  auto rq2 = a.post("/api/requests", {{"owner", "sam"}, {"session_id", "x"}, {"range_start_ms", 0}, {"range_end_ms", 60000}});
  int64_t rid2 = json::parse(rq2->body)["id"];
  auto up2 = s.post("/api/uploads", {{"kind", "full"}, {"bytes", 3}, {"session_id", "x"}, {"request_id", rid2}});
  std::string id2 = json::parse(up2->body)["id"];
  s.put("/api/uploads/" + id2 + "?offset=0", "abc");
  CHECK(s.post("/api/requests/" + std::to_string(rid2) + "/decision", {{"approve", false}})->status == 200);
  CHECK(!fs::exists(e.dir / "media" / (id2 + ".bin")));  // declined: deleted on the server
}

TEST("server: admin pairing, one-time code, revocation") {
  Env e;
  std::string err;
  auto adm = admin_keycert(e);
  Client ad(e, &adm);
  auto first = ad.post("/admin/login", {{"code", "000000"}});
  CHECK(first && first->status == 202);  // pending until approved on the console
  CHECK(e.srv->pending_admin().value_or("") != "");
  auto pairing = e.srv->accept_admin(&err);
  CHECK(pairing.has_value());
  CHECK_EQ(pairing->recovery_codes.size(), size_t{8});
  CHECK(ad.post("/admin/login", {{"code", "000000"}})->status == 401);
  std::string secret = *crypto::unbase32(pairing->totp_secret_b32);
  auto ok = ad.post("/admin/login", {{"code", crypto::totp(secret, unix_ms() / 1000)}});
  CHECK(ok && ok->status == 200);
  ad.token = json::parse(ok->body)["token"];
  auto st = ad.get("/admin/status");
  CHECK(st && st->status == 200);
  CHECK_EQ(json::parse(st->body)["media"]["cap_bytes"].get<int64_t>(), 55 * GB);

  CHECK(ad.post("/admin/groups", {{"name", "Crew"}})->status == 201);
  auto nu = ad.post("/admin/users", {{"username", "kai"}, {"group", "Crew"}, {"weekly_cap_gb", 9}});
  CHECK(nu && nu->status == 201);
  auto nj = json::parse(nu->body);
  CHECK_EQ(nj["setup_file"]["type"].get<std::string>(), std::string("gamelayers-setup"));
  CHECK(!nj["setup_file"]["p12_base64"].get<std::string>().empty());
  CHECK(ad.post("/admin/users/kai/cap", {{"weekly_cap_gb", 46}})->status == 400);

  // A member token can't reach admin routes.
  auto sam = e.srv->add_user("sam", "Crew", "member", 0, &err);
  Client s(e, &sam->device);
  s.login("sam", sam->temp_password);
  CHECK(s.get("/admin/status")->status == 403);
  CHECK(s.get("/api/me")->status == 200);
  // Recovery code works once.
  Client ad2(e, &adm);
  CHECK(ad2.post("/admin/login", {{"code", pairing->recovery_codes[0]}})->status == 200);
  CHECK(ad2.post("/admin/login", {{"code", pairing->recovery_codes[0]}})->status == 401);
  // Revoke sam's device: the session ends at once.
  CHECK(ad.post("/admin/devices/" + sam->fingerprint + "/revoke", json::object())->status == 200);
  CHECK(s.get("/api/me")->status == 401);
}
