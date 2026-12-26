#include "testing.h"
#include <fstream>
#include <sstream>
#include "gl/deadlock.h"
#include "gl/pack_engine.h"

using namespace gl;
using nlohmann::json;

static json sample() {
  std::ifstream f(std::string(GL_PACK_SAMPLES_DIR) + "/deadlock-match.json");
  if (!f) f.open("tests/samples/deadlock-match.json");  // on another PC they're next to the tests
  return json::parse(f, nullptr, false);
}

TEST("deadlock: which matches were on while it was recording") {
  auto h = [](int64_t id, int64_t start, int64_t took) { return json{{"match_id", id}, {"start_time", start}, {"match_duration_s", took}, {"hero_id", 4}}; };
  const int64_t t = 1'798'000'000;
  const json all = json::array({h(5, t + 4000, 1500), h(1, t - 90'000, 1800), h(3, t + 100, 1800), h(2, t - 2500, 1700), h(3, t + 100, 1800), h(9, t + 90'000, 1800), json(7), json{{"match_id", "x"}}});
  const auto m = deadlock::during(all, t * 1000, (t + 7200) * 1000, 35.5);
  CHECK_EQ(m.size(), (size_t)2);
  CHECK(m.size() == 2 && m[0].id == 3 && m[1].id == 5);
  CHECK_EQ(deadlock::during(json::array({h(2, t - 1000, 1700)}), t * 1000, (t + 600) * 1000, 35.5).size(), (size_t)1);  // the recording began half-way
  CHECK(deadlock::during(json::object(), 0, 1, 35.5).empty() && deadlock::during(json(), 0, 1, 35.5).empty());
}

TEST("deadlock: when the match clock started") {
  const std::string real("\x28\xb5\x2f\xfd\x00\x58\xc9\x00\x00{\"g\":57.484375,\"p\":1060}\n", 34);
  CHECK(deadlock::clock_answer(real) == 57.484375);
  CHECK(deadlock::clock_answer("{\"g\":61.5}\n") == 61.5);
  for (size_t n = 0; n + 2 < real.size(); ++n) CHECK(!deadlock::clock_answer(std::string_view(real).substr(0, n)) || n >= 33);
  for (const char* bad : {"", "{}", "{\"g\":null}", "{\"g\":-4}", "{\"g\":99999}", "[1]", "nothing"}) CHECK(!deadlock::clock_answer(bad));
  std::string packed = real;
  packed[6] = (char)((uint8_t)packed[6] | 4);  // really packed: not for us
  CHECK(!deadlock::clock_answer(packed));
}

TEST("deadlock: a real match becomes moments") {
  const auto a = sample();
  CHECK(a.is_object());
  int kills = 0, deaths = 0, won = 0;
  for (int64_t who = 1000; who < 1012; ++who) {
    const auto m = deadlock::read_match(a, who, 60'000, 3'600'000);
    CHECK(m.has_value());
    if (!m) return;
    int64_t k = 0, d = 0, ends = 0, last = 0;
    for (auto& x : m->marks) {
      const auto kind = x.detail["kind"].get<std::string>();
      k += kind == "kill", d += kind == "death", ends += kind == "end";
      CHECK(x.time_ms >= last && x.time_ms >= 60'000);
      CHECK((x.weight == "high") == (kind == "kill" || (kind == "end" && *m->won)));
      last = x.time_ms;
    }
    CHECK_EQ(k, m->kills);
    CHECK_EQ(d, m->deaths);
    CHECK_EQ(ends, 1);
    kills += (int)k, deaths += (int)d, won += *m->won;
  }
  CHECK_EQ(won, 6);
  CHECK(kills > 50 && deaths >= kills);  // some die to a tower
  // Two pauses, of 10 s at 161 and 5 s at 1308 (whole seconds: half a second more each).
  const auto m = deadlock::read_match(a, 1000, 60'000, 3'600'000);
  for (auto& x : m->marks) {
    const int64_t t = x.detail["clock_s"];
    CHECK_EQ(x.time_ms, 60'000 + t * 1000 + 500 + (t >= 161 ? 10'500 : 0) + (t >= 1308 ? 5'500 : 0));
  }
  // Only what's in the recording, and without the clock only the score.
  const auto half = deadlock::read_match(a, 1000, -600'000, 600'000);
  CHECK(half && half->marks.size() < m->marks.size() && half->kills == m->kills);
  const auto score = deadlock::read_match(a, 1000, std::nullopt, 3'600'000);
  CHECK(score && score->marks.empty() && score->won == m->won);
  CHECK(!deadlock::read_match(a, 5, 0, 1000));
  CHECK(!deadlock::read_match(json::array(), 1000, 0, 1000) && !deadlock::read_match(json(), 1000, 0, 1000));
}

TEST("deadlock: kills close together have a name") {
  json a = {{"match_id", 7}, {"duration_s", 900}, {"winning_team", 1}, {"players", json::array()}};
  json him = {{"account_id", 2}, {"player_slot", 8}, {"team", 0}, {"death_details", json::array()}};
  for (int t : {100, 200, 208, 219, 300, 300}) him["death_details"].push_back({{"game_time_s", t}, {"killer_player_slot", 3}});
  him["death_details"].push_back({{"game_time_s", 400}, {"killer_player_slot", nullptr}});
  a["players"].push_back({{"account_id", 1}, {"player_slot", 3}, {"team", 1}, {"kills", 6}});
  a["players"].push_back(him);
  const auto m = deadlock::read_match(a, 1, 0, 2'000'000);
  std::string said;
  for (auto& x : m->marks) said += x.label + ",";
  CHECK_EQ(said, std::string("Kill,Kill,Double kill,Triple kill,Kill,Double kill,Won the match,"));
  for (size_t i = 0; i < m->marks.size(); ++i) for (size_t k = 0; k < i; ++k) CHECK(m->marks[i].id != m->marks[k].id);
}

TEST("deadlock: a pack says it needs the service, and nothing else can be asked") {
  auto pack = [](const std::string& from) { return R"({"schema":2,"id":"deadlock","name":"Deadlock","version":1,"runs":["deadlock.exe"],"from":)" + from + "}"; };
  std::string why;
  const auto p = packs::read_pack(std::string_view(pack(R"({"site":{"kind":"after","service":"deadlock-api","server_s":35.5}})")), &why);
  CHECK(p && p->after == "deadlock-api" && p->rules.empty());
  if (!p) std::printf("    %s\n", why.c_str());
  for (const char* bad : {R"({"site":{"kind":"after"}})", R"({"site":{"kind":"after","service":"http://example.com"}})", R"({"site":{"kind":"after","service":"deadlock-api","server_s":"x"}})",
                          R"({"site":{"kind":"after","service":"deadlock-api"},"b":{"kind":"udp","port":5000}})", R"({"b":{"kind":"udp","port":5000}})"}) CHECK(!packs::read_pack(std::string_view(pack(bad)), &why));
}
