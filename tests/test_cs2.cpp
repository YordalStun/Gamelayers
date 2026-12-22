#include "testing.h"
#include "gl/config.h"
#include "gl/cs2.h"
#include "gl/match.h"
#include "gl/packs.h"

using namespace gl;
using nlohmann::json;

namespace {
const char* kMe = "76561198000000001";
// One game-state POST as CS2 sends it, for the player on this PC.
json state(const std::string& phase, int round, const std::string& rphase, int k, int d, int a, int mvps, int rk, int rhs,
           int ct = 0, int t = 0, const std::string& bomb = "", const std::string& win = "", const char* who = kMe) {
  json j = {{"provider", {{"name", "Counter-Strike: Global Offensive"}, {"appid", 730}, {"steamid", kMe}}},
            {"map", {{"mode", "competitive"}, {"name", "de_mirage"}, {"phase", phase}, {"round", round},
                     {"team_ct", {{"score", ct}}}, {"team_t", {{"score", t}}}}},
            {"round", {{"phase", rphase}}},
            {"player", {{"steamid", who}, {"name", "me"}, {"team", "CT"},
                        {"state", {{"health", 100}, {"round_kills", rk}, {"round_killhs", rhs}}},
                        {"match_stats", {{"kills", k}, {"assists", a}, {"deaths", d}, {"mvps", mvps}, {"score", k * 2}}}}},
            {"auth", {{"token", "tok"}}}};
  if (!bomb.empty()) j["round"]["bomb"] = bomb;
  if (!win.empty()) j["round"]["win_team"] = win;
  return j;
}
std::vector<std::string> labels(const cs2::Tracker::Out& o) {
  std::vector<std::string> v;
  for (auto& m : o.markers) v.push_back(m.label);
  return v;
}
}  // namespace

TEST("cs2: kills, headshots, deaths, assists and MVPs become markers") {
  cs2::Tracker tr;
  CHECK(tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0), "tok").markers.empty());  // first look: baseline only
  auto o = tr.feed(state("live", 0, "live", 2, 0, 0, 0, 2, 1), "tok");
  CHECK((labels(o) == std::vector<std::string>{"Headshot", "Kill"}));
  CHECK(o.markers[0].weight == "high");
  o = tr.feed(state("live", 0, "live", 2, 0, 1, 0, 2, 1), "tok");
  CHECK((labels(o) == std::vector<std::string>{"Assist"}));
  o = tr.feed(state("live", 0, "over", 2, 0, 1, 1, 2, 1, 1, 0, "", "CT"), "tok");
  CHECK((labels(o) == std::vector<std::string>{"MVP", "Round won"}));
  o = tr.feed(state("live", 1, "live", 2, 1, 1, 1, 0, 0, 1, 0), "tok");
  CHECK((labels(o) == std::vector<std::string>{"Death"}));
  CHECK(tr.stats()["kills"] == 2);
  CHECK(tr.stats()["headshots"] == 1);
  CHECK(tr.stats()["map_name"] == "Mirage");
  CHECK(tr.stats()["rounds_won"] == 1);
}

TEST("cs2: a wrong token is ignored") {
  cs2::Tracker tr;
  tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0), "tok");
  CHECK(tr.feed(state("live", 0, "live", 3, 0, 0, 0, 3, 0), "other").markers.empty());
}

TEST("cs2: 3K, 4K and Ace in one round, once each") {
  cs2::Tracker tr;
  tr.feed(state("live", 3, "live", 5, 2, 0, 0, 0, 0), "tok");
  CHECK((labels(tr.feed(state("live", 3, "live", 7, 2, 0, 0, 2, 0), "tok")) == std::vector<std::string>{"Kill", "Kill"}));
  CHECK((labels(tr.feed(state("live", 3, "live", 8, 2, 0, 0, 3, 0), "tok")) == std::vector<std::string>{"Kill", "3K"}));
  CHECK((labels(tr.feed(state("live", 3, "live", 10, 2, 0, 0, 5, 2), "tok")) ==
         std::vector<std::string>{"Headshot", "Headshot", "Ace"}));
  CHECK(tr.feed(state("live", 3, "live", 10, 2, 0, 0, 5, 2), "tok").markers.empty());
}

TEST("cs2: while you watch a teammate, their kills aren't yours") {
  cs2::Tracker tr;
  tr.feed(state("live", 2, "live", 1, 0, 0, 0, 0, 0), "tok");
  tr.feed(state("live", 2, "live", 1, 1, 0, 0, 0, 0), "tok");  // you died
  CHECK(tr.feed(state("live", 2, "live", 9, 3, 2, 1, 2, 2, 0, 0, "", "", "76561198000000099"), "tok").markers.empty());
  // Next round you're back, with your own totals unchanged.
  CHECK(tr.feed(state("live", 3, "freezetime", 1, 1, 0, 0, 0, 0), "tok").markers.empty());
  CHECK(tr.stats()["kills"] == 1);
}

TEST("cs2: warmup doesn't count, bomb events and the match result do") {
  cs2::Tracker tr;
  tr.feed(state("warmup", 0, "live", 0, 0, 0, 0, 0, 0), "tok");
  CHECK(tr.feed(state("warmup", 0, "live", 4, 1, 0, 0, 4, 1), "tok").markers.empty());
  tr.feed(state("live", 0, "freezetime", 0, 0, 0, 0, 0, 0), "tok");
  CHECK((labels(tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0, 0, 0, "planted"), "tok")) ==
         std::vector<std::string>{"Bomb planted"}));
  CHECK((labels(tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0, 0, 0, "defused"), "tok")) ==
         std::vector<std::string>{"Bomb defused"}));
  auto o = tr.feed(state("gameover", 24, "over", 0, 0, 0, 0, 0, 0, 13, 11, "", "CT"), "tok");
  CHECK((labels(o) == std::vector<std::string>{"Round won", "Victory"}));
  CHECK(tr.stats()["result"] == "Win");
}

TEST("cs2: knows when you're on a map and when you're in the menus") {
  cs2::Tracker tr;
  CHECK(!tr.on_map());
  tr.feed(state("warmup", 0, "live", 0, 0, 0, 0, 0, 0), "tok");
  CHECK(tr.on_map());
  json menu = {{"provider", {{"steamid", kMe}}}, {"player", {{"steamid", kMe}, {"activity", "menu"}}}, {"auth", {{"token", "tok"}}}};
  CHECK(tr.feed(menu, "tok").markers.empty());
  CHECK(!tr.on_map());
}

TEST("cs2: a new map starts a new match") {
  cs2::Tracker tr;
  tr.feed(state("live", 5, "live", 6, 3, 1, 1, 0, 0), "tok");
  json s = state("live", 0, "live", 0, 0, 0, 0, 0, 0);
  s["map"]["name"] = "de_inferno";
  CHECK(tr.feed(s, "tok").markers.empty());
  CHECK(tr.stats()["map_name"] == "Inferno");
  CHECK(!tr.stats().contains("result"));
}

TEST("cs2: config file, token and Steam libraries") {
  auto cfg = cs2::gsi_config(cs2::kPort, "abc123");
  CHECK(cfg.find("http://127.0.0.1:29170/") != std::string::npos);
  CHECK(cfg.find("\"player_match_stats\" \"1\"") != std::string::npos);
  CHECK(cs2::token_in_config(cfg) == "abc123");
  CHECK(cs2::token_in_config("nothing here").empty());
  const std::string vdf = R"("libraryfolders"
{
	"0"
	{
		"path"		"C:\\Program Files (x86)\\Steam"
		"apps" { "228980" "1" }
	}
	"1"
	{
		"path"		"D:\\SteamLibrary"
	}
})";
  auto libs = cs2::steam_libraries(vdf);
  CHECK(libs.size() == 2);
  CHECK(libs[0] == "C:\\Program Files (x86)\\Steam");
  CHECK(cs2::cfg_dir_in_library(libs[1]) ==
        "D:\\SteamLibrary\\steamapps\\common\\Counter-Strike Global Offensive\\game\\csgo\\cfg");
  CHECK(cs2::map_display_name("de_dust2") == "Dust2");
  CHECK(cs2::map_display_name("cs_office") == "Office");
}

TEST("packs: CS2 joins settings saved before it existed") {
  json old = {{"recording", {{"games", json::array({{{"id", "lol"}, {"name", "League of Legends"},
                                                     {"process", "League of Legends.exe"}, {"enabled", false}}})}}}};
  Config c = config_from_json(old);
  CHECK(c.games.size() == 2);
  CHECK(c.games[0].id == "lol");
  CHECK(!c.games[0].enabled);  // your choice stays
  CHECK(c.games[1].id == "cs2");
  CHECK(c.games[1].process == "cs2.exe");
  CHECK(!packs::add_missing(c));
  CHECK(packs::find("cs2") != nullptr);
  CHECK(Config::defaults().games.size() == 2);
}

TEST("cs2: the round going live is the shared moment") {
  cs2::Tracker tr;
  tr.feed(state("warmup", 0, "live", 0, 0, 0, 0, 0, 0), "tok");
  CHECK(tr.feed(state("live", 0, "freezetime", 0, 0, 0, 0, 0, 0), "tok").round_went_live == -1);
  CHECK(tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0), "tok").round_went_live == 0);
  CHECK(tr.feed(state("live", 0, "live", 0, 0, 0, 0, 0, 0), "tok").round_went_live == -1);
  CHECK(tr.mode() == "competitive");
}

TEST("match: CS2 friends in one match are found and lined up by the shared moment") {
  // You started recording 12 s before your friend, and your PC clock is 2.5 s fast.
  cs2::Anchor me{"de_mirage", "premier", 0, 1'766'400'002'500, 75'000};
  cs2::Anchor friend_{"de_mirage", "premier", 0, 1'766'400'000'000, 63'000};
  const auto a = cs2::anchor_key(me), b = cs2::anchor_key(friend_);
  auto back = cs2::parse_anchor_key(a);
  CHECK(back && back->rec_ms == 75'000 && back->map == "de_mirage" && back->round == 0);
  CHECK(same_match(a, b));
  CHECK(shared_moment_offset(a, b) == 12'000);  // their 0:51 is your 1:03
  cs2::Anchor other = friend_;
  other.map = "de_inferno";
  CHECK(!same_match(a, cs2::anchor_key(other)));
  other = friend_;
  other.unix_ms += 600'000;  // the next match on Mirage, ten minutes later
  CHECK(!same_match(a, cs2::anchor_key(other)));
  CHECK(!same_match(a, "lol-0123456789abcdef"));
  CHECK(same_match("lol-1", "lol-1"));
  CHECK(!shared_moment_offset("lol-1", "lol-1"));
  CHECK(!cs2::parse_anchor_key("cs2|de_mirage|premier"));
  CHECK(cs2::presence_key("de_mirage", "premier") == "cs2|de_mirage|premier");
}
