#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include "testing.h"
#include <httplib/httplib.h>
#include "crypto.h"
#include "gl/release_key.h"
#include "gl/invite.h"
#include "gl/lan.h"
#include "gl/version.h"
#include "db.h"
#include "encoder.h"
#include "gate.h"
#include "proc.h"
#include "server.h"
#include "settings.h"
#include <chrono>
#include <fstream>
#include <random>
#include <thread>

using namespace gl;
using namespace gl::server;
using nlohmann::json;

namespace {
struct Env {
  fs::path dir;
  std::unique_ptr<FriendServer> srv;
  explicit Env(std::function<void(Options&)> tweak = {}) {
    dir = fs::temp_directory_path() / ("gl_srv_" + random_hex(4));
    std::string err;
    auto r = FriendServer::init(dir, {"localhost", "127.0.0.1"}, 8443, &err);
    CHECK(r.has_value());
    Options o;
    o.data_dir = dir;
    o.port = 0;
    o.bind = "127.0.0.1";
    o.pbkdf2_iterations = 1000;  // fast for tests
    if (tweak) tweak(o);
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
    // The server under test listens on IPv4 only. Windows would try ::1 first and lose 2 s on every connection.
    c->set_hostname_addr_map({{"localhost", "127.0.0.1"}});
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

// What the app does with an invite: nothing but the code and what you typed goes in, a certificate comes out.
struct Door {
  Client c;
  explicit Door(Env& e) : c(e, nullptr) {}
  std::pair<int, json> post(const char* path, const json& b) {
    auto r = c.post(path, b);
    if (!r) return {-1, json::object()};
    return {r->status, json::parse(r->body, nullptr, false)};
  }
};
// The certificate inside a setup file, unpacked the way Windows does it.
crypto::KeyCert unpack(const json& setup) {
  auto kc = crypto::open_pkcs12(*crypto::unbase64(setup["p12_base64"]), setup["p12_password"]);
  CHECK(kc.has_value());
  return kc.value_or(crypto::KeyCert{});
}
std::string code_of(const std::string& line) { return parse_invite(line)->code; }

// A crew with its owner (sam) and one friend (alex), both signed in.
struct Crew {
  Env e;
  std::unique_ptr<Client> sam, alex;
  std::string invite;
  explicit Crew(std::function<void(Options&)> tweak = {}) : e(std::move(tweak)) {
    std::string err;
    Door door(e);
    auto [st, j] = door.post("/join", {{"code", code_of(*e.srv->setup_line(&err))}, {"username", "sam"}, {"display_name", "Sam"}, {"password", "sams-password"}, {"crew_name", "Night Owls"}});
    CHECK_EQ(st, 201);
    auto sk = unpack(j["setup_file"]);
    sam = std::make_unique<Client>(e, &sk);
    CHECK_EQ(sam->login("sam", "sams-password"), 200);
    invite = json::parse(sam->get("/api/me")->body)["invite"];
    auto [st2, j2] = door.post("/join", {{"code", code_of(invite)}, {"username", "alex"}, {"display_name", "Alexa \xF0\x9F\xA6\x89"}, {"password", "alexs-password"}});
    CHECK_EQ(st2, 201);
    auto ak = unpack(j2["setup_file"]);
    alex = std::make_unique<Client>(e, &ak);
    CHECK_EQ(alex->login("alex", "alexs-password", "pc-2"), 200);
  }
};
json body(const httplib::Result& r) { return r ? json::parse(r->body, nullptr, false) : json::object(); }
std::string send(Client& c, const json& meta, const std::string& data) {
  auto m = meta;
  m["bytes"] = data.size();
  auto up = c.post("/api/uploads", m);
  CHECK(up && (up->status == 201 || up->status == 200));
  std::string id = body(up).value("id", "");
  CHECK(c.put("/api/uploads/" + id + "?offset=0", data)->status == 200);
  return id;
}

// LAN Mode needs its port for TCP and UDP. The ones a system hands out by itself (49152 and up on Windows, 32768 and up
// on Linux) can go to another program between two lines of a test, so this looks for one below those.
bool port_free(int port, bool udp) {
  const auto s = ::socket(AF_INET, udp ? SOCK_DGRAM : SOCK_STREAM, udp ? IPPROTO_UDP : IPPROTO_TCP);
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons(static_cast<unsigned short>(port));
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  const bool ok = ::bind(s, reinterpret_cast<sockaddr*>(&at), sizeof at) == 0;
#ifdef _WIN32
  closesocket(s);
#else
  ::close(s);
#endif
  return ok;
}
int lan_test_port() {
  std::random_device any;
  for (int i = 0; i < 200; ++i) {
    const int p = 20000 + static_cast<int>(any() % 12000);
    if (port_free(p, true) && port_free(p, false)) return p;
  }
  return 0;
}

// Asks this PC whether the server is here, the way the app asks a network. 0 = nobody answered.
int ask_lan(int port, const std::string& tag, int wait_ms) {
  const LanQuestion q{tag, random_hex(4)};
  const auto s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(static_cast<unsigned short>(port));
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int got = 0;
  for (int t = 0; t < wait_ms && !got; t += 100) {  // its ear may not be open yet
    const auto text = lan_question(q.tag, q.nonce);
    ::sendto(s, text.data(), static_cast<int>(text.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{0, 100'000};
    if (::select(static_cast<int>(s) + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
    char buf[256];
    const auto n = ::recvfrom(s, buf, sizeof buf, 0, nullptr, nullptr);
    if (n > 0) got = read_lan_answer(std::string_view(buf, static_cast<size_t>(n)), q).value_or(0);
    else std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
#ifdef _WIN32
  closesocket(s);
#else
  ::close(s);
#endif
  return got;
}
}  // namespace

TEST("crypto: only our own signature on a release counts") {
  const std::string ours = "2WPoQPYGYXslMvbWpQmjor+3T2Ty3S5Rn6ZtqOirWRkH524GQP+1xUWs7We1v/SwXthv3B3gYEZ3fOgTZd+Usw==", list = "{\"build\": 7}";
  const std::string sig = "Ndg3UhMuvUjuv2UNMENATYRomn9aTSipuMA3SjI7IhzLP6rnDJ12QKOvHvonO/j00xn5d2UvPTHjjX5A6OEeRQ==\n";
  const std::string other = crypto::base64(std::string(64, 'x'));
  CHECK(signed_by_us(list, sig, {ours}, crypto::verify_p256));
  CHECK(signed_by_us(list, sig, {other, ours}, crypto::verify_p256));  // a new key beside the old one
  CHECK(!signed_by_us("{\"build\": 8}", sig, {ours}, crypto::verify_p256));
  CHECK(!signed_by_us(list + "\n", sig, {ours}, crypto::verify_p256));
  CHECK(!signed_by_us(list, sig, {other}, crypto::verify_p256));
  CHECK(!signed_by_us(list, sig, {}, crypto::verify_p256));
  CHECK(!signed_by_us(list, "", {ours}, crypto::verify_p256));
  CHECK(!signed_by_us(list, crypto::base64(std::string(64, '\0')), {ours}, crypto::verify_p256));
  auto changed = *read_64(sig);
  changed[40] ^= 1;
  CHECK(!signed_by_us(list, crypto::base64(changed), {ours}, crypto::verify_p256));
}

TEST("server: crypto helpers") {
  auto h = crypto::hash_password("hunter22", 1000);
  CHECK(crypto::verify_password("hunter22", h));
  CHECK(!crypto::verify_password("hunter23", h));
  CHECK(!crypto::verify_password("x", "garbage"));
  CHECK_EQ(*crypto::unbase64(crypto::base64("hello!?")), std::string("hello!?"));
  auto ca = crypto::make_ca("t", 10);
  CHECK(ca.has_value());
  auto dev = crypto::make_client_cert(*ca, "sam", "member", 10);
  CHECK(dev.has_value());
  CHECK_EQ(crypto::cert_common_name(dev->cert_pem), std::string("sam"));
  auto p12 = crypto::make_pkcs12(*dev, ca->cert_pem, "x", "pw");
  CHECK(p12.has_value());
  CHECK_EQ(crypto::open_pkcs12(*p12, "pw")->cert_pem, dev->cert_pem);
  CHECK(!crypto::open_pkcs12(*p12, "other").has_value());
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
  CHECK_EQ(nocert.get("/api/version")->status, 401);
  auto other_ca = crypto::make_ca("someone else", 10);
  auto stranger = crypto::make_client_cert(*other_ca, "sam", "owner", 10);
  Client foreign(e, &*stranger);
  foreign.quiet = true;
  CHECK(!foreign.get("/api/version"));  // a certificate from anywhere else is refused by TLS itself
  CHECK(!foreign.get("/join/hello"));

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
  CHECK(mj["must_change_password"].get<bool>());

  auto pw = s.post("/api/password", {{"old_password", sam->temp_password}, {"new_password", "a-better-pass"}});
  CHECK(pw && pw->status == 200);
  CHECK(!json::parse(s.get("/api/me")->body)["must_change_password"].get<bool>());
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

TEST("server: an owner sets up, a friend joins with the invite") {
  Env e;
  std::string err;
  CHECK(!e.srv->has_owner());
  auto line = e.srv->setup_line(&err);
  CHECK(line.has_value());
  auto inv = parse_invite(*line);
  CHECK(inv.has_value());
  CHECK_EQ(inv->port, e.srv->port());

  // The app checks this before it sends anything.
  Door door(e);
  auto hello = body(door.c.get("/join/hello"));
  CHECK_EQ(authority_tag(crypto::cert_fingerprint_pem(hello["ca_pem"])), inv->tag);

  auto [ls, look] = door.post("/join/lookup", {{"code", inv->code}});
  CHECK_EQ(ls, 200);
  CHECK_EQ(look["kind"].get<std::string>(), std::string("setup"));

  auto try_join = [&](json b, const std::string& code) { b["code"] = code; auto r = door.post("/join", b); return std::pair{r.first, r.second.value("why", "")}; };
  CHECK_EQ(try_join({{"username", "sam"}, {"password", "short"}, {"crew_name", "Owls"}}, inv->code).second, std::string("short_password"));
  CHECK_EQ(try_join({{"username", "s am"}, {"password", "long-enough"}, {"crew_name", "Owls"}}, inv->code).second, std::string("bad_username"));
  auto [os, oj] = door.post("/join", {{"code", to_lower(inv->code)}, {"username", "sam"}, {"display_name", " Sam  the Great "}, {"password", "long-enough"}, {"crew_name", "Owls"}});
  CHECK_EQ(os, 201);
  CHECK(oj["owner"].get<bool>());
  CHECK(e.srv->has_owner());
  CHECK_EQ(door.post("/join/lookup", {{"code", inv->code}}).first, 404);  // works once
  CHECK(!e.srv->setup_line(&err).has_value());

  auto sk = unpack(oj["setup_file"]);
  Client sam(e, &sk);
  CHECK_EQ(sam.login("sam", "long-enough"), 200);
  auto me = body(sam.get("/api/me"));
  CHECK_EQ(me["name"].get<std::string>(), std::string("Sam the Great"));
  CHECK(me["is_admin"].get<bool>());
  auto crew = parse_invite(me["invite"].get<std::string>());
  CHECK(crew.has_value());
  CHECK_EQ(crew->tag, inv->tag);

  auto [fs_, fj] = door.post("/join/lookup", {{"code", crew->code}});
  CHECK_EQ(fs_, 200);
  CHECK_EQ(fj["crew"].get<std::string>(), std::string("Owls"));
  CHECK_EQ(fj["members"][0].get<std::string>(), std::string("Sam the Great"));
  CHECK_EQ(fj["seats_left"].get<int>(), 4);
  CHECK_EQ(try_join({{"username", "SAM"}, {"password", "long-enough"}}, crew->code).second, std::string("username_taken"));
  CHECK_EQ(try_join({{"username", "kai"}, {"display_name", "sam the great"}, {"password", "long-enough"}}, crew->code).second, std::string("name_taken"));
  auto [ks, kj] = door.post("/join", {{"code", crew->code}, {"username", "kai"}, {"display_name", "Kai"}, {"password", "long-enough"}});
  CHECK_EQ(ks, 201);
  auto kk = unpack(kj["setup_file"]);
  Client kai(e, &kk);
  CHECK_EQ(kai.login("kai", "long-enough", "pc-k"), 200);
  CHECK(!body(kai.get("/api/me"))["is_admin"].get<bool>());
  CHECK_EQ(body(kai.get("/api/me"))["invite"].get<std::string>(), std::string());
  // Sam sees Kai turn up.
  CHECK_EQ(kai.post("/api/presence", {{"state", "idle"}, {"client_build", this_build().build}})->status, 200);
  auto g = body(sam.get("/api/group"));
  CHECK_EQ(g["members"].size(), size_t{2});
  CHECK_EQ(g["members"][0]["name"].get<std::string>(), std::string("Kai"));
  CHECK_EQ(g["members"][0]["state"].get<std::string>(), std::string("idle"));

  // Three more and the crew is full.
  for (std::string n : {"riv", "jo", "mel"}) CHECK_EQ(try_join({{"username", n}, {"password", "long-enough"}}, crew->code).first, 201);
  CHECK_EQ(try_join({{"username", "late"}, {"password", "long-enough"}}, crew->code).second, std::string("crew_full"));
  CHECK_EQ(door.post("/join/lookup", {{"code", crew->code}}).second["seats_left"].get<int>(), 0);
}

TEST("server: the gate blocks who keeps knocking, never the crew") {
  constexpr int64_t kMin = 60'000;
  CHECK_EQ(Gate::address("::ffff:203.0.113.7"), std::string("203.0.113.7"));
  CHECK_EQ(Gate::address("2001:db8:1:2:3:4:5:6"), Gate::address("2001:db8:1:2::99"));
  CHECK(Gate::address("2001:db8:1:2::1") != Gate::address("2001:db8:1:3::1"));
  Gate g;
  int64_t t = 1'000'000'000;
  auto knock = [&](const std::string& ip) { const auto k = g.enter(ip, t); if (k) g.leave(k); return k != 0; };
  // Now and then is fine, for hours.
  for (int i = 0; i < 600; ++i, t += 3000) CHECK(knock("203.0.113.1"));
  // Hammering isn't, and it takes longer each time.
  auto hammer = [&] { int n = 0; while (knock("203.0.113.9")) CHECK(++n < 100); return n; };
  const int first = hammer();
  CHECK(first >= 50 && first <= 60);
  CHECK_EQ(g.blocked(t), 1);
  t += 14 * kMin; CHECK(!knock("203.0.113.9"));
  t += 2 * kMin; CHECK(knock("203.0.113.9"));
  hammer();
  t += 59 * kMin; CHECK(!knock("203.0.113.9"));
  t += 2 * kMin; hammer();
  t += 23 * 60 * kMin; CHECK(!knock("203.0.113.9"));
  CHECK_EQ(g.new_blocks().size(), (size_t)3);
  CHECK(g.new_blocks().empty());
  CHECK(knock("203.0.113.1"));
  // Somebody who signed in, and this network, can do as they like.
  g.known("203.0.113.2", t);
  for (int i = 0; i < 1000; ++i) CHECK(knock("203.0.113.2") && knock("192.168.1.20") && knock("::ffff:10.0.0.3") && knock("127.0.0.1") && knock("fe80::1%3"));
  t += 25 * 60 * kMin;
  int again = 0; while (knock("203.0.113.2")) CHECK(++again < 100);  // a day later it's a stranger again
  // Connections that stay open without signing in: a few for one, half the server for all.
  std::vector<int64_t> open;
  for (int i = 0; i < 20; ++i) if (auto k = g.enter("198.51.100.1", t)) open.push_back(k);
  CHECK_EQ(open.size(), (size_t)Gate::kAtOnce);
  for (int i = 2; i < 60; ++i) if (auto k = g.enter("198.51.100." + std::to_string(i), t)) open.push_back(k);
  CHECK_EQ(open.size(), (size_t)Gate::kStrangers);
  g.known("198.51.100.1", t);  // signs in: makes room
  CHECK(g.enter("198.51.100.99", t) != 0);
  for (auto k : open) g.leave(k);
  CHECK(knock("198.51.100.200"));
}

TEST("server: a real server hangs up on who keeps knocking") {
  Env e([](Options& o) { o.gate_local_too = true; });
  int answered = 0, refused = 0;
  for (int i = 0; i < 90; ++i) {
    httplib::SSLClient c("127.0.0.1", e.srv->port());
    c.enable_server_certificate_verification(false);
    c.set_connection_timeout(2);
    (c.Get("/api/version") ? answered : refused)++;
  }
  CHECK(answered >= 50 && answered <= 75);
  CHECK(refused >= 15);
}

TEST("server: without a certificate only the join door opens, and it locks") {
  Env e;
  std::string err;
  Client n(e, nullptr);
  for (auto p : {"/api/version", "/api/me", "/api/group", "/api/multicam", "/api/requests", "/admin/overview", "/admin/users", "/", "/join/", "/join/other"})
    CHECK_EQ(n.get(p)->status, 401);
  for (auto p : {"/api/login", "/api/presence", "/api/uploads", "/api/requests", "/admin/settings"}) {
    auto r = n.post(p, {{"username", "sam"}});
    CHECK(r && r->status == 401);
  }
  const auto big = n.post("/join", {{"code", std::string(70'000, 'A')}});
  CHECK(!big || big->status == 413);  // it hangs up before all of it is in: Windows may not get to read the answer
  Door door(e);
  CHECK_EQ(door.post("/join/lookup", json::array()).first, 404);
  for (int i = 0; i < 4; ++i) CHECK_EQ(door.post("/join/lookup", {{"code", "AAAA-BBBB-CC"}}).first, 404);
  CHECK_EQ(door.post("/join/lookup", {{"code", "AAAA-BBBB-CC"}}).first, 429);
  CHECK_EQ(door.post("/join", {{"code", code_of(*e.srv->setup_line(&err))}, {"username", "sam"}, {"password", "long-enough"}, {"crew_name", "x"}}).first, 429);  // even the right one
}

TEST("server: a new PC with a one-time code, blocked PCs, removed people") {
  Crew k;
  Door door(k.e);
  auto line = body(k.alex->post("/api/new-pc", json::object()))["line"].get<std::string>();
  auto [ls, look] = door.post("/join/lookup", {{"code", code_of(line)}});
  CHECK_EQ(look["kind"].get<std::string>(), std::string("device"));
  CHECK_EQ(look["username"].get<std::string>(), std::string("alex"));
  CHECK_EQ(door.post("/join", {{"code", code_of(line)}, {"password", "wrong-password"}}).first, 401);  // the code alone isn't enough
  auto [js, j] = door.post("/join", {{"code", code_of(line)}, {"password", "alexs-password"}});
  CHECK_EQ(js, 201);
  CHECK_EQ(door.post("/join", {{"code", code_of(line)}, {"password", "alexs-password"}}).first, 404);  // works once
  auto kc = unpack(j["setup_file"]);
  Client second(k.e, &kc);
  CHECK_EQ(second.login("alex", "alexs-password", "pc-3"), 200);
  CHECK_EQ(k.alex->get("/api/me")->status, 200);  // the first PC keeps working

  auto people = body(k.sam->get("/admin/users"));
  CHECK_EQ(people["users"].size(), size_t{2});
  CHECK_EQ(people["users"][1]["devices"].size(), size_t{2});
  auto fp = people["users"][1]["devices"][1]["fingerprint"].get<std::string>();
  CHECK_EQ(k.sam->post("/admin/devices/" + fp + "/revoke", json::object())->status, 200);
  CHECK_EQ(second.get("/api/me")->status, 401);  // ends at once
  CHECK_EQ(second.login("alex", "alexs-password", "pc-3"), 401);
  CHECK_EQ(k.alex->get("/api/me")->status, 200);

  CHECK_EQ(k.sam->post("/admin/users/sam/remove", json::object())->status, 400);
  auto id = send(*k.alex, {{"kind", "clip"}, {"session_id", "x"}, {"title", "Ace"}}, "clip-bytes");
  CHECK_EQ(k.sam->post("/admin/users/alex/remove", json::object())->status, 200);
  CHECK_EQ(k.alex->get("/api/me")->status, 401);
  CHECK(!fs::exists(k.e.dir / "media" / (id + ".bin")));
  CHECK_EQ(body(k.sam->get("/api/multicam"))["videos"].size(), size_t{0});
}

TEST("server: names, who is online, last seen") {
  Crew k([](Options& o) { o.presence_fresh_ms = 1500; });
  auto member = [&](const std::string& user) {
    const json g = body(k.sam->get("/api/group"));
    for (auto& m : g["members"]) if (m["username"] == user) return m;
    return json();
  };
  CHECK_EQ(member("alex")["state"].get<std::string>(), std::string("offline"));
  CHECK_EQ(member("alex")["last_seen_utc"].get<std::string>(), std::string());
  auto p = body(k.alex->post("/api/presence", {{"state", "in_game"}, {"game_id", "lol"}, {"game_name", "League of Legends"}}));
  const int64_t rev = p["rev"];
  CHECK_EQ(p["waiting"].get<int>(), 0);
  auto m = member("alex");
  CHECK_EQ(m["state"].get<std::string>(), std::string("in_game"));
  CHECK_EQ(m["game"].get<std::string>(), std::string("League of Legends"));
  CHECK(!m["since_utc"].get<std::string>().empty());
  CHECK_EQ(body(k.alex->post("/api/presence", {{"state", "in_game"}, {"game_id", "lol"}, {"game_name", "League of Legends"}}))["rev"].get<int64_t>(), rev);  // nothing new to see
  CHECK(body(k.alex->post("/api/presence", {{"state", "idle"}}))["rev"].get<int64_t>() > rev);
  // The app says goodbye when it closes.
  k.alex->post("/api/presence", {{"state", "offline"}});
  CHECK_EQ(member("alex")["state"].get<std::string>(), std::string("offline"));
  CHECK(!member("alex")["last_seen_utc"].get<std::string>().empty());
  // Or just goes quiet.
  k.alex->post("/api/presence", {{"state", "idle"}});
  CHECK_EQ(member("alex")["state"].get<std::string>(), std::string("idle"));
  std::this_thread::sleep_for(std::chrono::milliseconds(1700));
  CHECK_EQ(member("alex")["state"].get<std::string>(), std::string("offline"));

  CHECK_EQ(k.alex->post("/api/profile", {{"name", "  Owl\nLady "}})->status, 200);
  CHECK_EQ(member("alex")["name"].get<std::string>(), std::string("Owl Lady"));
  CHECK_EQ(k.alex->post("/api/profile", {{"name", "SAM"}})->status, 400);  // taken
  CHECK_EQ(k.alex->post("/api/profile", {{"name", std::string(25, 'x')}})->status, 400);
  CHECK_EQ(k.alex->post("/api/profile", {{"name", 5}})->status, 400);
  CHECK_EQ(k.sam->post("/admin/users/alex/name", {{"name", "Alex"}})->status, 200);
  CHECK_EQ(member("alex")["name"].get<std::string>(), std::string("Alex"));
  CHECK_EQ(k.alex->login("alex", "alexs-password", "pc-2"), 200);  // signing in still uses the user name
}

TEST("server: asking for clips, start to finish") {
  Crew k;
  auto ask = [&](const json& extra = json::object()) {
    json b = {{"owner", "sam"}, {"session_id", "s1"}, {"game_id", "lol"}, {"game_name", "League of Legends"}, {"range_start_ms", 1000}, {"range_end_ms", 61000}, {"note", "that ace"}};
    b.update(extra);
    return k.alex->post("/api/requests", b);
  };
  auto of = [&](Client& c, int64_t id) {
    const json all = body(c.get("/api/requests"));
    for (auto& r : all["requests"]) if (r["id"] == id) return r;
    return json(json::object());
  };
  auto act = [](Client& c, int64_t id, const std::string& what, const json& b = json::object()) { return c.post("/api/requests/" + std::to_string(id) + "/" + what, b)->status; };

  int64_t a = body(ask())["id"];
  CHECK_EQ(body(ask())["id"].get<int64_t>(), a);  // asked twice: still one
  CHECK_EQ(body(k.sam->post("/api/presence", {{"state", "idle"}}))["waiting"].get<int>(), 1);
  auto r = of(*k.sam, a);
  CHECK(r["for_me"].get<bool>());
  CHECK_EQ(r["note"].get<std::string>(), std::string("that ace"));
  CHECK_EQ(r["requester_name"].get<std::string>().substr(0, 5), std::string("Alexa"));

  // Sam says yes before the clip has gone up: it goes out by itself when it has.
  CHECK_EQ(act(*k.alex, a, "decision", {{"approve", true}}), 404);
  CHECK_EQ(act(*k.sam, a, "decision", {{"approve", true}}), 200);
  CHECK_EQ(of(*k.alex, a)["status"].get<std::string>(), std::string("pending"));
  CHECK_EQ(body(k.sam->post("/api/presence", {{"state", "idle"}}))["waiting"].get<int>(), 0);
  auto up = k.sam->post("/api/uploads", {{"kind", "full"}, {"request_id", a}, {"session_id", "s1"}, {"bytes", 8}});
  CHECK_EQ(up->status, 201);
  std::string id = body(up)["id"];
  CHECK_EQ(k.sam->put("/api/uploads/" + id + "?offset=0", "FULL")->status, 200);
  CHECK_EQ(of(*k.alex, a)["sent_bytes"].get<int>(), 4);
  // The app was closed half-way: the same file carries on, a different one starts over.
  auto again = k.sam->post("/api/uploads", {{"kind", "full"}, {"request_id", a}, {"session_id", "s1"}, {"bytes", 8}});
  CHECK_EQ(body(again)["id"].get<std::string>(), id);
  CHECK_EQ(body(again)["offset"].get<int>(), 4);
  CHECK_EQ(k.sam->put("/api/uploads/" + id + "?offset=4", "CLIP")->status, 200);
  CHECK_EQ(of(*k.alex, a)["status"].get<std::string>(), std::string("approved"));
  CHECK_EQ(k.alex->get("/api/uploads/" + id + "/media")->body, std::string("FULLCLIP"));
  CHECK_EQ(act(*k.sam, a, "decision", {{"approve", false}}), 409);
  // Taken back afterwards.
  CHECK(k.alex->c->Delete("/api/uploads/" + id, k.alex->h())->status == 404);
  CHECK(k.sam->c->Delete("/api/uploads/" + id, k.sam->h())->status == 200);
  CHECK_EQ(of(*k.alex, a)["status"].get<std::string>(), std::string("expired"));
  CHECK_EQ(k.alex->get("/api/uploads/" + id + "/media")->status, 404);

  // Changed their mind; recording gone; declined.
  int64_t b = body(ask({{"range_end_ms", 62000}}))["id"];
  CHECK_EQ(act(*k.sam, b, "cancel"), 404);
  CHECK_EQ(act(*k.alex, b, "cancel"), 200);
  CHECK_EQ(of(*k.sam, b)["status"].get<std::string>(), std::string("cancelled"));
  int64_t g = body(ask({{"range_end_ms", 63000}}))["id"];
  CHECK_EQ(act(*k.alex, g, "unavailable"), 404);
  CHECK_EQ(act(*k.sam, g, "unavailable"), 200);
  CHECK_EQ(of(*k.alex, g)["status"].get<std::string>(), std::string("unavailable"));

  // Any clip at all, answered with one Sam picks.
  CHECK_EQ(k.alex->post("/api/requests", {{"owner", "sam"}, {"kind", "any"}})->status, 400);
  int64_t n = body(k.alex->post("/api/requests", {{"owner", "sam"}, {"kind", "any"}, {"note", "your best one this week"}}))["id"];
  auto clip = send(*k.sam, {{"kind", "clip"}, {"request_id", n}, {"session_id", "s9"}, {"title", "Pentakill"}}, "penta");
  CHECK_EQ(of(*k.alex, n)["status"].get<std::string>(), std::string("approved"));
  CHECK_EQ(k.alex->get("/api/uploads/" + clip + "/media")->body, std::string("penta"));
  auto v = body(k.alex->get("/api/multicam"))["videos"][0];
  CHECK_EQ(v["title"].get<std::string>(), std::string("Pentakill"));
  CHECK_EQ(v["owner_name"].get<std::string>(), std::string("Sam"));
}

TEST("server: transfers stream, keep to the speed limit and resume") {
  Crew k;
  std::string data(300'000, '\0');
  for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<char>(i * 131 + (i >> 8));
  // 300 KB at 4 Mbps (500 KB/s) takes at least half a second each way.
  CHECK_EQ(k.sam->post("/admin/settings", {{"in_mbps", 4}, {"out_mbps", 4}})->status, 200);
  int64_t t0 = steady_ms();
  auto id = send(*k.alex, {{"kind", "multicam"}, {"session_id", "s1"}, {"game_name", "League of Legends"}}, data);
  CHECK(steady_ms() - t0 >= 450);
  t0 = steady_ms();
  auto got = k.sam->get("/api/uploads/" + id + "/media?bytes=300000");
  CHECK(steady_ms() - t0 >= 450);
  CHECK(got && got->body == data);
  CHECK_EQ(k.sam->get("/api/uploads/" + id + "/media?bytes=299999")->status, 412);  // changed since: start over
  CHECK_EQ(k.sam->post("/admin/settings", {{"in_mbps", 0}, {"out_mbps", 0}})->status, 200);
  auto rest = k.sam->c->Get("/api/uploads/" + id + "/media", {{"Authorization", "Bearer " + k.sam->token}, {"Range", "bytes=299990-"}});
  CHECK_EQ(rest->status, 206);
  CHECK_EQ(rest->body, data.substr(299990));
  auto o = body(k.sam->get("/admin/overview"));
  CHECK_EQ(o["traffic"]["month_in"].get<int64_t>(), int64_t{300'000});
  CHECK(o["traffic"]["month_out"].get<int64_t>() >= 300'000);
  CHECK_EQ(o["media"]["multicam_bytes"].get<int64_t>(), int64_t{300'000});

  // A connection that drops part-way: what arrived counts.
  auto up = k.alex->post("/api/uploads", {{"kind", "multicam"}, {"session_id", "s2"}, {"bytes", data.size()}});
  std::string id2 = body(up)["id"];
  size_t sent = 0;
  auto h = k.alex->h();
  k.alex->c->Put("/api/uploads/" + id2 + "?offset=0", h, data.size(), [&](size_t off, size_t, httplib::DataSink& sink) {
    if (off >= 200'000) return false;
    sent = off + 50'000;
    return sink.write(data.data() + off, 50'000);
  }, "application/octet-stream");
  int64_t offset = 0;
  for (int i = 0; i < 100 && offset < 200'000; ++i) {
    offset = body(k.alex->get("/api/uploads/" + id2)).value("offset", int64_t{0});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK_EQ(offset, int64_t{200'000});
  CHECK_EQ(k.alex->put("/api/uploads/" + id2 + "?offset=" + std::to_string(offset), data.substr(static_cast<size_t>(offset)))->status, 200);
  CHECK(k.sam->get("/api/uploads/" + id2 + "/media")->body == data);
}

TEST("server: admin pages are the owner's only") {
  Crew k;
  for (auto p : {"/admin/overview", "/admin/users", "/admin/storage", "/admin/settings", "/admin/encoding", "/admin/log"}) {
    CHECK_EQ(k.sam->get(p)->status, 200);
    CHECK_EQ(k.alex->get(p)->status, 403);
  }
  CHECK_EQ(k.alex->post("/admin/settings", {{"retention_days", 1}})->status, 403);
  CHECK_EQ(k.alex->post("/admin/users/sam/reset-password", json::object())->status, 403);

  auto set = [&](const json& j) { return k.sam->post("/admin/settings", j)->status; };
  CHECK_EQ(set({{"public_address", "https://owls.example.net:9000/"}, {"retention_days", 14}, {"max_members", 6}}), 200);
  auto s = body(k.sam->get("/admin/settings"));
  CHECK_EQ(s["address"].get<std::string>(), std::string("owls.example.net:9000"));
  CHECK_EQ(s["retention_days"].get<int>(), 14);
  auto inv = parse_invite(body(k.sam->get("/api/me"))["invite"].get<std::string>());
  CHECK_EQ(inv->host, std::string("owls.example.net"));
  CHECK_EQ(set({{"retention_days", 0}}), 400);
  CHECK_EQ(set({{"public_address", "not an address"}}), 400);
  CHECK_EQ(set({{"media_cap_gb", 5}}), 400);  // less than what full-quality clips keep
  CHECK_EQ(set({{"encode_codec", "vvc"}}), 400);
  CHECK_EQ(set({{"encode_start", "25:00"}}), 400);
  CHECK_EQ(set({{"encode_on", true}, {"encode_start", "02:30"}, {"encode_height", 720}}), 200);
  CHECK_EQ(body(k.sam->get("/admin/encoding"))["settings"]["encode_start"].get<std::string>(), std::string("02:30"));

  // A new invite ends the old one.
  auto crew = body(k.sam->get("/admin/users"))["crews"][0];
  auto old = code_of(crew["invite"]);
  auto fresh = code_of(body(k.sam->post("/admin/crews/" + std::to_string(crew["id"].get<int>()) + "/invite", json::object()))["invite"]);
  CHECK(old != fresh);
  Door door(k.e);
  CHECK_EQ(door.post("/join/lookup", {{"code", old}}).first, 404);
  CHECK_EQ(door.post("/join/lookup", {{"code", fresh}}).first, 200);
  CHECK_EQ(k.sam->post("/admin/crews/1/name", {{"name", "Day Owls"}})->status, 200);
  CHECK_EQ(body(k.alex->get("/api/group"))["group"].get<std::string>(), std::string("Day Owls"));

  // A forgotten password: a temporary one, changed at the next sign-in.
  auto pw = body(k.sam->post("/admin/users/alex/reset-password", json::object()))["temp_password"].get<std::string>();
  CHECK_EQ(k.alex->get("/api/me")->status, 401);
  CHECK_EQ(k.alex->login("alex", pw, "pc-2"), 200);
  CHECK_EQ(k.alex->post("/api/password", {{"old_password", pw}, {"new_password", "brand-new-one"}})->status, 200);

  auto id = send(*k.alex, {{"kind", "multicam"}, {"session_id", "s1"}, {"game_name", "CS2"}}, "0123456789");
  auto files = body(k.sam->get("/admin/storage"))["files"];
  CHECK_EQ(files.size(), size_t{1});
  CHECK(k.sam->c->Delete("/admin/storage/" + id, k.sam->h())->status == 200);
  CHECK(!fs::exists(k.e.dir / "media" / (id + ".bin")));
  const json entries = body(k.sam->get("/admin/log"));
  for (const char* what : {"renamed the crew to Day Owls", "changed the picture size to 720p, switched making games smaller on, changed the start of the quiet hours to 02:30",
                           "changed the places in the crew to 6, changed the address to owls.example.net:9000, changed how long videos are kept to 14 days"}) {
    bool there = false;
    for (auto& l : entries["entries"]) there |= l["what"] == what && l["who"] == "Sam";
    CHECK(there);
  }
  // Codes and passwords never end up in the log.
  const std::string log = k.sam->get("/admin/log")->body;
  CHECK(log.find(fresh) == std::string::npos && log.find(pw) == std::string::npos);
}

TEST("server: a server from before the admin pages upgrades itself") {
  fs::path dir = fs::temp_directory_path() / ("gl_old_" + random_hex(4));
  std::string err;
  CHECK(FriendServer::init(dir, {"localhost"}, 8443, &err).has_value());
  fs::remove(dir / "gamelayers.db");
  {
    db::Db d((dir / "gamelayers.db").string());
    db::migrate_v1(d);
    d.run("INSERT INTO groups(name,invite_code,created_ms) VALUES('Crew','K7QF-9TMB-X4',1)");
    d.run("INSERT INTO users(username,pass_hash,role,group_id,created_ms) VALUES('alex','x','member',1,1)");
    d.run("INSERT INTO users(username,pass_hash,role,group_id,created_ms) VALUES('sam','x','owner',1,1)");
    d.set_setting("server_url", "https://owls.example.net:8443");
  }
  {
    Options o;
    o.data_dir = dir;
    FriendServer s(o);
    CHECK(s.open(&err));
    CHECK(s.has_owner());
    auto users = s.list_users();
    CHECK_EQ(users[0]["username"].get<std::string>(), std::string("sam"));
    CHECK(users[0]["is_admin"].get<bool>() && !users[1]["is_admin"].get<bool>());
    CHECK_EQ(users[1]["name"].get<std::string>(), std::string("alex"));
    CHECK_EQ(s.invite_lines()[0].second.substr(0, 30), std::string("owls.example.net/K7QF-9TMB-X4/"));
    FriendServer twice(o);
    CHECK(twice.open(&err));  // nothing left to do the second time
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST("server: helper programs run, pause and stop") {
#ifndef _WIN32
  auto r = run_program({"/bin/sh", "-c", "echo one; echo two; echo oops >&2; exit 3"});
  CHECK_EQ(r.code, 3);
  CHECK_EQ(r.out, std::string("one\ntwo\n"));
  CHECK_EQ(r.err, std::string("oops"));
  CHECK_EQ(run_program({"/no/such/program"}).code, 127);
  std::atomic<int> ticks{0};
  auto p = Proc::start({"/bin/sh", "-c", "while true; do echo tick; sleep 0.05; done"}, [&](const std::string&) { ++ticks; }, nullptr);
  CHECK(!p->wait(400));
  p->pause(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  int at = ticks;
  CHECK(at > 2);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK(ticks - at <= 1);
  p->pause(false);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK(ticks > at + 1);
#else
  auto r = run_program({find_program("cmd").string(), "/c", "echo one& exit 3"});
  CHECK_EQ(r.code, 3);
  CHECK_EQ(r.out, std::string("one\n"));
#endif
}

TEST("server: quiet hours follow the owner's clock") {
  RunSettings s;
  const int64_t noon_utc = 1'797'940'800'000;  // 2026-12-22 12:00 UTC
  CHECK_EQ(minutes_of_day(noon_utc, 0), 12 * 60);
  CHECK_EQ(minutes_of_day(noon_utc, -13 * 60), 23 * 60);
  CHECK_EQ(minutes_of_day(noon_utc, 13 * 60 + 30), 90);
}

TEST("server: shared games get smaller, the sound stays exactly the same") {
  Tools tools;
  if (!tools.ready() || tools.encoders_for("h264").empty()) { std::printf("    (skipped: no ffmpeg here)\n"); return; }
  Crew k;
  // Two seconds of 720p with two sound tracks, wastefully large.
  auto big = k.e.dir / "big.mp4";
  auto mk = run_program({tools.ffmpeg(), "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=60:duration=2", "-f", "lavfi", "-i", "sine=440:duration=2",
                         "-f", "lavfi", "-i", "sine=660:duration=2", "-map", "0", "-map", "1", "-map", "2", "-c:v", "libx264", "-preset", "ultrafast", "-b:v", "20M", "-minrate", "20M", "-bufsize", "20M", "-pix_fmt", "yuv420p",
                         "-c:a", "aac", big.string()});
  if (mk.code != 0) { std::printf("    (skipped: this ffmpeg can't make the test video)\n"); return; }
  const std::string data = *read_file(big);
  auto id = send(*k.alex, {{"kind", "multicam"}, {"session_id", "s1"}, {"game_name", "CS2"}, {"duration_ms", 2000}}, data);
  auto clip = send(*k.alex, {{"kind", "clip"}, {"session_id", "s1"}, {"title", "Ace"}}, data);
  CHECK_EQ(k.sam->post("/admin/settings", {{"encode_codec", "h264"}, {"encode_height", 480}, {"encode_fps", 30}})->status, 200);
  CHECK_EQ(k.sam->post("/admin/encoding/run", json::object())->status, 200);
  json e;
  for (int i = 0; i < 300; ++i) {
    e = body(k.sam->get("/admin/encoding"));
    if (e["recent"].size()) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK_EQ(e["recent"].size(), size_t{1});
  if (e["recent"].empty()) { std::printf("    %s\n", e.dump().c_str()); return; }
  CHECK_EQ(e["recent"][0]["state"].get<std::string>(), std::string("done"));
  CHECK(e["saved_bytes"].get<int64_t>() > 0);
  auto small = k.sam->get("/api/uploads/" + id + "/media")->body;
  CHECK(small.size() < data.size() / 2);
  auto out = k.e.dir / "small.mp4";
  atomic_write(out, small);
  auto m = tools.probe(out);
  CHECK(m.has_value());
  CHECK_EQ(m->height, 480);
  CHECK_EQ(m->audio_tracks, 2);
  CHECK(m->fps > 29 && m->fps < 31);
  CHECK_EQ(tools.audio_checksums(out), tools.audio_checksums(big));
  CHECK(tools.audio_checksums(big).size() > 128);
  CHECK(k.sam->get("/api/uploads/" + clip + "/media")->body == data);  // clips are never touched
}

TEST("server: LAN Mode is found on the network, and only while it's on") {
  const int own = lan_test_port();
  CHECK(own > 0);
  Crew c([&](Options& o) { o.port = own; });
  const std::string tag = parse_invite(c.invite)->tag;
  const int port = c.e.srv->port();
  auto beat = [&] { return body(c.alex->post("/api/presence", {{"state", "idle"}, {"client_build", this_build().build}, {"lan", true}, {"lan_waiting", 3}, {"lan_waiting_bytes", 5000}})); };
  CHECK_EQ(ask_lan(port, tag, 300), 0);
  auto off = beat();
  CHECK(!off["lan_mode"].get<bool>() && !off["lan"].get<bool>());

  CHECK_EQ(c.alex->post("/admin/settings", {{"lan_mode", true}})->status, 403);  // the owner's switch
  const int64_t before = unix_ms();
  CHECK_EQ(c.sam->post("/admin/settings", {{"lan_mode", true}, {"lan_since_ms", 5}})->status, 200);
  CHECK_EQ(ask_lan(port, tag, 5000), port);
  CHECK_EQ(ask_lan(port, "AAAAAAAAAAAAAAAAAAAA", 300), 0);  // another crew's app gets no answer
  auto on = beat();
  CHECK(on["lan_mode"].get<bool>() && on["lan"].get<bool>());
  CHECK(on["lan_since_ms"].get<int64_t>() >= before && on["now_ms"].get<int64_t>() >= before);
  // Something else changed: it doesn't start again.
  CHECK_EQ(c.sam->post("/admin/settings", {{"retention_days", 9}, {"lan_mode", true}})->status, 200);
  CHECK_EQ(beat()["lan_since_ms"].get<int64_t>(), on["lan_since_ms"].get<int64_t>());

  CHECK_EQ(c.alex->get("/admin/lan")->status, 403);
  auto page = body(c.sam->get("/admin/lan"));
  CHECK(page["on"].get<bool>());
  CHECK_EQ(page["problem"].get<std::string>(), std::string());
  CHECK(page["disk_total"].get<int64_t>() > 0);
  for (auto& p : page["people"]) {
    CHECK_EQ(p["found"].get<bool>(), p["username"] == "alex");
    if (p["username"] == "alex") { CHECK_EQ(p["waiting"].get<int>(), 3); CHECK_EQ(p["waiting_bytes"].get<int>(), 5000); CHECK_EQ(p["mbps"].get<int>(), 0); }
  }
  // How it's connected and how fast: measured by the PC, shown to the owner.
  CHECK_EQ(c.alex->put("/api/lan/test", std::string(8'000'000, 'x'))->status, 200);
  c.alex->post("/api/presence", {{"state", "idle"}, {"lan", true}, {"lan_mbps", 940}, {"lan_over", "cable"}});
  auto of_alex = [&] {
    const json now = body(c.sam->get("/admin/lan"));
    for (auto& p : now["people"]) if (p["username"] == "alex") return p;
    return json();
  };
  CHECK_EQ(of_alex()["mbps"].get<int>(), 940);
  CHECK_EQ(of_alex()["over"].get<std::string>(), std::string("cable"));
  beat();  // nothing new about the speed: what's known stays
  CHECK_EQ(of_alex()["mbps"].get<int>(), 940);
  c.alex->post("/api/presence", {{"state", "idle"}, {"lan", false}});  // left this network
  CHECK(!of_alex()["found"].get<bool>() && of_alex()["mbps"].get<int>() == 0);

  CHECK_EQ(c.sam->post("/admin/settings", {{"lan_mode", false}})->status, 200);
  CHECK_EQ(ask_lan(port, tag, 300), 0);
  CHECK(!beat()["lan"].get<bool>());
  CHECK_EQ(c.alex->put("/api/lan/test", std::string(1000, 'x'))->status, 409);
}

TEST("server: what LAN Mode stores has no limits and stays until the owner deletes it") {
  // Ten bytes for everything, five of them for clips, two a week for each person.
  Crew c([](Options& o) { o.lan_keep_free = 0; o.media_cap_bytes = 10; o.full_reserve_bytes = 5; o.default_weekly_cap = 2; });
  std::string err;
  const std::string big(3000, 'x');
  json game = {{"kind", "game"}, {"session_id", "s1"}, {"game_id", "lol"}, {"game_name", "League"}, {"match_key", "m1"}, {"start_utc", "2026-12-30T20:00:00Z"}, {"duration_ms", 1800000}, {"lan", true}};
  auto start = [&](Client& who, json m, size_t bytes) { m["bytes"] = bytes; return who.post("/api/uploads", m); };
  // Off: an original recording isn't taken, whatever the app says.
  auto no = start(*c.alex, game, big.size());
  CHECK_EQ(no->status, 409);
  CHECK_EQ(body(no)["why"].get<std::string>(), std::string("lan_off"));

  CHECK(c.e.srv->change_settings({{"lan_mode", true}}, &err));
  json quiet = game;
  quiet["lan"] = false;  // an app that isn't on this network says so
  CHECK_EQ(start(*c.alex, quiet, big.size())->status, 409);
  const std::string id = send(*c.alex, game, big);
  json copy = game;
  copy["kind"] = "multicam";
  const std::string small = send(*c.alex, copy, big);
  copy["lan"] = false;
  CHECK_EQ(start(*c.alex, copy, big.size())->status, 413);
  // Sent again after the app lost track of it: the same one, already done.
  auto again = start(*c.alex, game, big.size());
  CHECK_EQ(again->status, 200);
  CHECK_EQ(body(again)["id"].get<std::string>(), id);
  CHECK_EQ(body(again)["status"].get<std::string>(), std::string("ready"));
  // One that broke off carries on where it was.
  json second = game;
  second["session_id"] = "s2";
  const std::string half = body(start(*c.alex, second, 10))["id"];
  CHECK_EQ(c.alex->put("/api/uploads/" + half + "?offset=0", "0123")->status, 200);
  auto more = body(start(*c.alex, second, 10));
  CHECK_EQ(more["id"].get<std::string>(), half);
  CHECK_EQ(more["offset"].get<int>(), 4);

  // Not in the counts that have limits.
  auto media = c.e.srv->status()["media"];
  CHECK_EQ(media["used_bytes"].get<int64_t>(), int64_t{0});
  CHECK_EQ(media["lan_bytes"].get<int64_t>(), int64_t{6004});
  CHECK_EQ(media["lan_files"].get<int>(), 2);
  CHECK_EQ(body(c.alex->get("/api/me"))["used_bytes"].get<int64_t>(), int64_t{0});

  // A month later, with hardly any space set aside: an ordinary video goes, these stay.
  json plain = {{"kind", "clip"}, {"session_id", "s3"}, {"title", "ace"}};
  const std::string clip = send(*c.sam, plain, "clip");
  {
    db::Db d((c.e.dir / "gamelayers.db").string());
    d.run("UPDATE uploads SET created_ms=created_ms-?", {int64_t{30} * 86400000});
  }
  c.e.srv->maintenance();
  auto list = body(c.sam->get("/api/multicam"))["videos"];
  CHECK_EQ(list.size(), size_t{2});
  for (auto& v : list) {
    CHECK(v["lan"].get<bool>());
    CHECK_EQ(v["until_utc"].get<std::string>(), std::string());
    CHECK(v["id"] == id || v["id"] == small);
  }

  // Only the owner deletes them, several at once.
  auto mine = c.alex->c->Delete("/api/uploads/" + id, c.alex->h());
  CHECK_EQ(mine->status, 403);
  CHECK_EQ(body(mine)["why"].get<std::string>(), std::string("lan_kept"));
  // Someone who leaves the crew leaves these behind, with their name on them.
  CHECK(c.e.srv->remove_user("alex", &err));
  list = body(c.sam->get("/api/multicam"))["videos"];
  CHECK_EQ(list.size(), size_t{2});
  CHECK_EQ(list[0]["owner"].get<std::string>(), std::string());
  CHECK_EQ(list[0]["owner_name"].get<std::string>().substr(0, 5), std::string("Alexa"));
  auto files = body(c.sam->get("/admin/storage"))["files"];
  CHECK(files[0]["lan"].get<bool>() && files[0]["who"].get<std::string>().substr(0, 5) == "Alexa");
  auto gone = body(c.sam->post("/admin/storage/delete", {{"ids", {id, small, "ffff"}}}));
  CHECK_EQ(gone["deleted"].get<int>(), 2);
  CHECK_EQ(gone["freed_bytes"].get<int>(), 6000);
  CHECK(!fs::exists(c.e.dir / "media" / (id + ".bin")));
  CHECK_EQ(body(c.sam->get("/api/multicam"))["videos"].size(), size_t{0});
}

TEST("server: LAN Mode stops at a full disk, not before") {
  Crew c([](Options& o) { o.lan_keep_free = int64_t{1} << 60; });
  std::string err;
  CHECK(c.e.srv->change_settings({{"lan_mode", true}}, &err));
  auto up = c.alex->post("/api/uploads", {{"kind", "game"}, {"session_id", "s1"}, {"bytes", 100}, {"lan", true}});
  CHECK_EQ(up->status, 201);
  auto r = c.alex->put("/api/uploads/" + body(up)["id"].get<std::string>() + "?offset=0", std::string(100, 'x'));
  CHECK_EQ(r->status, 507);
  CHECK_EQ(body(r)["why"].get<std::string>(), std::string("full"));
}

TEST("server: a game that says afterwards which match it was") {
  Crew c;
  auto send = [&](const char* session, const char* key) {
    const auto r = c.alex->post("/api/uploads", {{"kind", "multicam"}, {"bytes", 1000}, {"session_id", session}, {"game_id", "deadlock"}, {"game_name", "Deadlock"}, {"match_key", key}, {"start_utc", "2026-12-25T20:00:00Z"}, {"duration_ms", 1000}});
    CHECK_EQ(r->status, 201);
  };
  send("s1", "");
  send("s2", "pk1|deadlock|own:1;");
  for (const char* s : {"s1", "s2"}) CHECK_EQ(c.alex->post("/api/played", {{"session_id", s}, {"match_key", "pk1|deadlock|abc:5;"}, {"start_ms", 1000000}, {"duration_ms", 1000}})->status, 200);
  CHECK_EQ(c.sam->post("/api/played", {{"session_id", "s1"}, {"match_key", "somebody else's"}, {"start_ms", 1000000}, {"duration_ms", 1000}})->status, 200);
  db::Db d((c.e.dir / "gamelayers.db").string());
  db::Stmt q(d.raw(), "SELECT session_id,match_key FROM uploads ORDER BY session_id");
  std::string got;
  while (q.step()) got += q.str(0) + "=" + q.str(1) + " ";
  CHECK_EQ(got, std::string("s1=pk1|deadlock|abc:5; s2=pk1|deadlock|own:1; "));
}

TEST("server: who played a match, with score and moments") {
  Crew c;
  json mine = {{"session_id", "s1"}, {"game_id", "lol"}, {"game_name", "League"}, {"match_key", "m1"}, {"start_ms", 1000000}, {"duration_ms", 1800000},
               {"score", {{"kills", 12}, {"deaths", 3}, {"assists", 7}}}, {"moments", {{{"t", 61000}, {"type", "kill"}, {"label", "Kill"}}}}};
  CHECK_EQ(c.alex->post("/api/played", mine)->status, 200);
  mine["score"]["kills"] = 13;  // sent again: replaces it
  mine["zero_ms"] = -4200;      // where the game's clock is at zero: lines two recordings up
  CHECK_EQ(c.alex->post("/api/played", mine)->status, 200);
  CHECK_EQ(c.alex->post("/api/played", {{"game_id", "lol"}})->status, 400);
  mine["moments"] = json::array();
  for (int i = 0; i < 5000; ++i) mine["moments"].push_back({{"t", i}, {"type", "kill"}, {"label", "a label of some length"}});
  CHECK_EQ(c.alex->post("/api/played", mine)->status, 413);
  auto got = body(c.sam->get("/api/played?from=0&to=2000000"))["played"];
  CHECK_EQ(got.size(), size_t{1});
  CHECK_EQ(got[0]["owner"].get<std::string>(), std::string("alex"));
  CHECK_EQ(got[0]["score"]["kills"].get<int>(), 13);
  CHECK_EQ(got[0]["moments"][0]["t"].get<int>(), 61000);
  CHECK_EQ(got[0].value("zero_ms", 0), -4200);
  // Someone who isn't sure of it leaves it out, and it stays out.
  CHECK_EQ(c.sam->post("/api/played", {{"session_id", "s2"}, {"start_ms", 900000}})->status, 200);
  for (auto& p : body(c.alex->get("/api/played?from=0&to=2000000"))["played"]) if (p["owner"] == "sam") CHECK(!p.contains("zero_ms"));
  // A whole match may be asked for in full quality.
  CHECK_EQ(c.sam->post("/api/requests", {{"owner", "alex"}, {"session_id", "s1"}, {"range_start_ms", 0}, {"range_end_ms", 1800000 * 2}})->status, 201);
  CHECK_EQ(c.sam->post("/api/requests", {{"owner", "alex"}, {"session_id", "s1"}, {"range_start_ms", 0}, {"range_end_ms", 1800000 * 9}})->status, 400);
  CHECK_EQ(body(c.sam->get("/api/played?from=1000001&to=2000000"))["played"].size(), size_t{0});
  CHECK_EQ(c.sam->get("/api/played?from=x")->status, 400);
}
