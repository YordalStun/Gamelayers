#include "testing.h"
#include "gl/invite.h"
#include "gl/lan.h"
#include "gl/match.h"
#include "gl/session.h"
#include "gl/util.h"

using namespace gl;

TEST("invite: written and read back") {
  Invite v{"friends.example.net", 8443, "K7QF-9TMB-X4", authority_tag(std::string(64, 'a'))};
  CHECK_EQ(v.tag.size(), size_t{20});
  const std::string line = format_invite(v);
  CHECK_EQ(line, "friends.example.net/K7QF-9TMB-X4/" + v.tag);
  auto r = parse_invite(line);
  CHECK(r && r->host == v.host && r->port == 8443 && r->code == v.code && r->tag == v.tag);
  v.host = "2001:db8::7";
  v.port = 9000;
  r = parse_invite(format_invite(v));
  CHECK(r && r->host == v.host && r->port == 9000);
  CHECK_EQ(r->url(), std::string("https://[2001:db8::7]:9000"));
}

TEST("invite: pasted the way people paste") {
  const std::string tag = "ABCDEFGHIJKLMNOPQRST";
  auto r = parse_invite("hey! join my crew:\n  https://owls.example:9000/k7qf-9tmb-x4/" + tag + "/  see you there");
  CHECK(r && r->host == "owls.example" && r->port == 9000 && r->code == "K7QF-9TMB-X4" && r->tag == tag);
  std::string why;
  CHECK(!parse_invite("", &why));
  CHECK(why.find("Paste") == 0);
  CHECK(!parse_invite("K7QF-9TMB-X4", &why));
  CHECK(!parse_invite("owls.example/K7QF-9TMB-X4", &why));  // an old or shortened line
  CHECK(why.find("whole line") != std::string::npos);
  CHECK(!parse_invite("owls.example/K7QF-9TMB-X4/ABCDEF", &why));
  CHECK(!parse_invite("owls.example:99999/K7QF-9TMB-X4/" + tag, &why));
  CHECK(!parse_invite("ow ls/K7QF-9TMB-0O/" + tag, &why));
}

TEST("invite: addresses") {
  CHECK_EQ(format_address(*parse_address("https://owls.example:8443/x")), std::string("owls.example"));
  CHECK_EQ(format_address(*parse_address(" 203.0.113.7:9000 ")), std::string("203.0.113.7:9000"));
  CHECK_EQ(format_address(*parse_address("[::1]:9000")), std::string("[::1]:9000"));
  for (auto bad : {"", "owls.example:", "owls.example:abc", "a b", "owls!.example", ":8443", "-x"}) CHECK(!parse_address(bad));
  for (auto h : {"192.168.1.20", "10.0.0.1", "172.20.1.1", "localhost", "gaming-pc", "nas.local", "fd00::1"}) CHECK(is_private_host(h));
  for (auto h : {"203.0.113.7", "172.40.1.1", "owls.example", "2001:db8::1", "fcowls.example"}) CHECK(!is_private_host(h));
}

TEST("invite: names") {
  std::string why;
  CHECK_EQ(tidy_display_name("  Night   Owl \t"), std::string("Night Owl"));
  CHECK_EQ(tidy_display_name("Zo\xC3\xAB"), std::string("Zo\xC3\xAB"));
  CHECK_EQ(tidy_display_name("Sam\xE2\x80\x8B"), std::string("Sam"));  // a zero-width space can't make a second Sam
  CHECK(tidy_display_name(" \n ", &why).empty());
  CHECK(tidy_display_name("\xFF\xFE").empty());
  std::string e24, e25;
  for (int i = 0; i < 25; ++i) { if (i < 24) e24 += "\xC3\xAB"; e25 += "\xC3\xAB"; }
  CHECK_EQ(tidy_display_name(e24), e24);  // counted in letters, not bytes
  CHECK(tidy_display_name(e25).empty());
  CHECK_EQ(tidy_code("k7qf 9tmb x4"), std::string("K7QF-9TMB-X4"));
  CHECK(tidy_code("K7QF-9TMB-X").empty());
  CHECK(tidy_code("K7QF-9TMB-O0").empty());
}

TEST("LAN Mode: the question and the answer") {
  const LanQuestion q{"ABCDEFGHJKLMNPQRSTUV", "f00d1234"};
  const auto packet = lan_question(q.tag, q.nonce);
  const auto got = read_lan_question(packet);
  CHECK(got.has_value());
  CHECK_EQ(got->tag, q.tag);
  CHECK_EQ(got->nonce, q.nonce);
  const auto answer = lan_answer(q, 8443);
  CHECK(answer.size() <= packet.size() + 5);  // no use for making someone else's network busy
  CHECK_EQ(read_lan_answer(answer, q).value_or(0), 8443);
  // Another crew's, an old one, and nonsense.
  CHECK(!read_lan_answer(answer, {q.tag, "f00d1235"}));
  CHECK(!read_lan_answer(answer, {"ABCDEFGHJKLMNPQRSTUW", q.nonce}));
  CHECK(!read_lan_answer(lan_answer(q, 0), q));
  CHECK(!read_lan_answer(lan_answer(q, 70000), q));
  CHECK(!read_lan_answer(packet, q));
  for (const char* bad : {"", " ", "LobbyTapes?", "LobbyTapes? 1 A", "LobbyTapes? 2 A B", "LobbyTapes? 1 A B C", "LobbyTapes? 1  B", "LobbyTapes? 1 A! B", "GET / HTTP/1.1"})
    CHECK(!read_lan_question(bad));
  CHECK(!read_lan_question(std::string(500, 'A')));
  CHECK_EQ(plain_ip("::ffff:192.168.1.5"), std::string("192.168.1.5"));
  CHECK_EQ(plain_ip("::FFFF:10.0.0.7"), std::string("10.0.0.7"));
  CHECK_EQ(plain_ip("fd00::12"), std::string("fd00::12"));
  CHECK_EQ(plain_ip("8.8.8.8"), std::string("8.8.8.8"));
}

TEST("LAN Mode: the app says hello once, and never over a game") {
  const int64_t party = 1'798'000'000'000;
  CHECK(!welcome_to_lan(0, false, 0, false));      // off
  CHECK(!welcome_to_lan(0, false, party, false));  // on, but this PC isn't there
  CHECK(!welcome_to_lan(0, true, party, true));    // in a game: later
  CHECK(welcome_to_lan(0, true, party, false));
  CHECK(!welcome_to_lan(party, true, party, false));  // said already, also after the Wi-Fi was gone for a moment
  CHECK(welcome_to_lan(party, true, party + 86'400'000, false));  // switched on again another day
  CHECK_EQ(lan_mbps(8'000'000, 64), 1000);
  CHECK_EQ(lan_mbps(8'000'000, 6400), 10);
  CHECK_EQ(lan_mbps(8'000'000, 0), 0);
  CHECK_EQ(lan_mbps(0, 100), 0);
}

TEST("LAN Mode: this PC's networks, and matches that still have to be sent") {
  for (auto& n : local_networks()) {
    const auto a = parse_address(n.ip);
    CHECK(a.has_value() && n.ip.rfind("127.", 0) != 0);
    CHECK(n.broadcast != n.ip);
  }
  Session s;
  s.started_utc = "2026-12-30T20:00:00Z";
  const int64_t then = *parse_utc_iso(s.started_utc), day = 86'400'000;
  CHECK(!waits_for_lan(s, then));
  s.extra["lan"] = {{"status", "waiting"}};
  CHECK(waits_for_lan(s, then + day));
  CHECK(!waits_for_lan(s, then + 15 * day));
  s.extra["lan"]["status"] = "uploading";
  CHECK(waits_for_lan(s, then + day));
  for (const char* done : {"uploaded", "cancelled", "?"}) {
    s.extra["lan"]["status"] = done;
    CHECK(!waits_for_lan(s, then));
  }
  s.extra["lan"] = "waiting";  // not what this app writes
  CHECK(!waits_for_lan(s, then));
}

TEST("multicam: recordings line up on the game's clock, and videos get back in step") {
  std::vector<Marker> ms;
  CHECK(!game_clock_zero(ms));
  auto add = [&](int64_t rec, double game) {
    Marker m;
    m.time_ms = rec;
    if (game >= 0) m.detail = {{"game_time_s", game}};
    ms.push_back(m);
  };
  add(5'000, -1);  // a mark of your own has no game time
  CHECK(!game_clock_zero(ms));
  add(312'400, 300.0);
  add(612'390, 600.0);
  add(700'000, 640.0);  // one that came in late
  CHECK(game_clock_zero(ms) == 12'400);
  ms.clear();
  add(100'000, 160.0);  // the recording began a minute into the game
  CHECK(game_clock_zero(ms) == -60'000);

  CHECK(catch_up_rate(0, 1) == 1 && catch_up_rate(50, 1) == 1 && catch_up_rate(-50, 1) == 1);
  CHECK(catch_up_rate(50, 0.9f) < 1 && catch_up_rate(20, 0.9f) == 1);  // once it's at it, it finishes the job
  CHECK(catch_up_rate(300, 1) < 1 && catch_up_rate(-300, 1) > 1);
  CHECK(catch_up_rate(5000, 1) == 0.8f && catch_up_rate(-5000, 1) == 1.25f);
  // From 700 ms behind to in step, looking ten times a second.
  double off = -700;
  float r = 1;
  int looks = 0;
  for (; looks < 200 && std::abs(off) >= 25; ++looks) { r = catch_up_rate((int64_t)off, r); off += 100 * (r - 1); }
  CHECK(looks < 60);
}
