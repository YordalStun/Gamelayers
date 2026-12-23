#include "testing.h"
#include "gl/invite.h"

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
