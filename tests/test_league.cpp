#include "testing.h"
#include "gl/league.h"

using namespace gl;
using namespace gl::league;
using nlohmann::json;

static const char* kSample = R"({"Events":[
 {"EventID":0,"EventName":"GameStart","EventTime":0.05},
 {"EventID":1,"EventName":"MinionsSpawning","EventTime":65.0},
 {"EventID":2,"EventName":"FirstBlood","EventTime":190.2,"Recipient":"Sam"},
 {"EventID":3,"EventName":"ChampionKill","EventTime":190.2,"KillerName":"Sam","VictimName":"Enemy1","Assisters":["Alex"]},
 {"EventID":4,"EventName":"ChampionKill","EventTime":250.0,"KillerName":"Enemy2","VictimName":"Sam","Assisters":[]},
 {"EventID":5,"EventName":"ChampionKill","EventTime":300.0,"KillerName":"Alex","VictimName":"Enemy3","Assisters":["sam"]},
 {"EventID":6,"EventName":"Multikill","EventTime":1862.0,"KillerName":"Sam","KillStreak":5},
 {"EventID":7,"EventName":"BaronKill","EventTime":2200.0,"KillerName":"Sam","Stolen":"True","Assisters":[]},
 {"EventID":8,"EventName":"DragonKill","EventTime":900.0,"KillerName":"Enemy2","DragonType":"Fire","Stolen":"False","Assisters":[]},
 {"EventID":9,"EventName":"TurretKilled","EventTime":800.0,"KillerName":"Minion_T100L","TurretKilled":"Turret_T2_R_03_A"},
 {"EventID":10,"EventName":"GameEnd","EventTime":2400.0,"Result":"Win"},
 {"EventName":"Broken"}
]})";

TEST("league: parse events and ids") {
  auto ev = parse_events(json::parse(kSample));
  CHECK_EQ(ev.size(), size_t{11});
  CHECK_EQ(ev[3].name, std::string("ChampionKill"));
  CHECK_EQ(ev[6].id, 6);
  CHECK(parse_events(json::object()).empty());
  CHECK(parse_events(json::parse("[]")).empty());
}

TEST("league: player names with and without tag") {
  CHECK(same_player("Sam#EUW", "sam"));
  CHECK(same_player("Sam", "Sam#NA1"));
  CHECK(!same_player("Sam", "Samwise"));
  CHECK(!same_player("", ""));
  CHECK_EQ(parse_active_player(json("Sam#EUW")), std::string("Sam#EUW"));
  CHECK_EQ(parse_active_player(json{{"riotId", "Sam#EUW"}}), std::string("Sam#EUW"));
}

TEST("league: clock maps game time to recording time") {
  Clock c;
  // Recording started 40 s before the game clock hit 0 (loading screen).
  c.sync(10.0, 50000);
  CHECK_EQ(c.offset_ms, int64_t{40000});
  CHECK_EQ(c.to_rec_ms(190.2), int64_t{230200});
  Clock neg;
  neg.sync(100.0, 1000);  // recording started mid-game
  CHECK_EQ(neg.to_rec_ms(50.0), int64_t{0});
  CHECK_EQ(*parse_game_time(json{{"gameTime", 12.5}}), 12.5);
}

TEST("league: events become the right markers for this player") {
  auto ev = parse_events(json::parse(kSample));
  Clock c;
  c.sync(0.0, 30000);
  std::vector<Marker> got;
  for (auto& e : ev)
    if (auto m = to_marker(e, "Sam#EUW", c)) got.push_back(*m);
  // FirstBlood, Kill, Death, Assist, Pentakill, Baron steal, Dragon (enemy), Victory
  CHECK_EQ(got.size(), size_t{8});
  auto find = [&](const char* id) -> const Marker* { for (auto& m : got) if (m.id == id) return &m; return nullptr; };
  CHECK(find("lol_2") && find("lol_2")->label == "First blood" && find("lol_2")->weight == "high");
  CHECK(find("lol_3") && find("lol_3")->label == "Kill" && find("lol_3")->time_ms == 220200);
  CHECK(find("lol_4") && find("lol_4")->label == "Death" && find("lol_4")->weight == "normal");
  CHECK(find("lol_5") && find("lol_5")->label == "Assist");
  CHECK(find("lol_6") && find("lol_6")->label == "Pentakill" && find("lol_6")->weight == "high");
  CHECK(find("lol_7") && find("lol_7")->label == "Baron steal" && find("lol_7")->weight == "high");
  CHECK(find("lol_8") && find("lol_8")->weight == "normal" && find("lol_8")->detail["dragon"] == "Fire");
  CHECK(find("lol_9") == nullptr);  // minion took the turret
  CHECK(find("lol_10") && find("lol_10")->label == "Victory");
  for (auto& m : got) CHECK(m.source == MarkerSource::Api);
}

TEST("league: match stats for the active player, safe on junk") {
  auto pl = json::parse(R"([
    {"riotId":"Sam#EUW","championName":"Ahri","team":"ORDER","level":14,
     "scores":{"kills":7,"deaths":2,"assists":9,"creepScore":180,"wardScore":12.6}},
    {"riotId":"Ann#EUW","championName":"Lux","team":"ORDER","scores":{"kills":5}},
    {"riotId":"Bob#NA1","championName":"Zed","team":"CHAOS","scores":{"kills":11}},
    null, 5
  ])");
  auto st = league::match_stats(pl, json::parse(R"({"gameMode":"CLASSIC","gameTime":1234.6})"), "Sam#EUW");
  CHECK(st.value("champion", "") == "Ahri");
  CHECK(st.value("kills", 0) == 7);
  CHECK(st.value("deaths", 0) == 2);
  CHECK(st.value("assists", 0) == 9);
  CHECK(st.value("cs", 0) == 180);
  CHECK(st.value("wards", 0) == 13);
  CHECK(st.value("team_kills", 0) == 12);
  CHECK(st.value("mode", "") == "CLASSIC");
  CHECK(league::match_stats(pl, json(), "Nobody").empty());
  CHECK(league::match_stats(json("x"), json(), "Sam").empty());
  league::Event e; e.name = "GameEnd"; e.raw = json::parse(R"({"Result":"Win"})");
  CHECK(league::game_result(e) == "Win");
  e.raw = json::parse(R"({"Result":3})");
  CHECK(league::game_result(e).empty());
}
