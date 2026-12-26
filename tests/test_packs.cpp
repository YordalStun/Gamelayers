#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include "gl/match.h"
#include "gl/pack_engine.h"
#include "gl/pack_index.h"
#include "gl/pack_io.h"
#include "gl/pack_replay.h"
#include "gl/unpack.h"
#include "gl/util.h"
#include "testing.h"

using namespace gl;
using namespace gl::packs;
using nlohmann::json;

namespace {
struct Fake : Values {
  std::map<std::string, Val> now_v, was_v;
  Val get(const std::string& n, bool before) const override { auto& m = before ? was_v : now_v; auto i = m.find(n); return i == m.end() ? Val() : i->second; }
  Val most(const std::string&, double, bool high) const override { return high ? Val(90) : Val(10); }
  double now() const override { return 5000; }
};
std::string calc(const char* text, const Values& v) {
  std::string why;
  const Expr e = Expr::parse(text, &why);
  return e ? e.eval(v).known() ? e.eval(v).text() : "?" : "wrong: " + why;
}
std::vector<std::string> labels(const std::vector<Marker>& m) { std::vector<std::string> o; for (auto& x : m) o.push_back(x.label); return o; }
std::string joined(const std::vector<std::string>& v) { std::string s; for (auto& x : v) s += (s.empty() ? "" : " | ") + x; return s; }
}  // namespace

TEST("packs: the rule language counts, compares and looks back") {
  Fake v;
  v.now_v = {{"kills", 3}, {"car.speed", 20.5}, {"name", "Bob"}, {"flag", true}, {"bits", 5}};
  v.was_v = {{"kills", 2}, {"car.speed", 100}, {"name", "Bob"}, {"flag", false}};
  CHECK_EQ(calc("1 + 2 * 3", v), "7");
  CHECK_EQ(calc("(1 + 2) * 3 - -1", v), "10");
  CHECK_EQ(calc("7 % 4 / 2", v), "1.5");
  CHECK_EQ(calc("kills + 1", v), "4");
  CHECK_EQ(calc("rose(kills)", v), "1");
  CHECK_EQ(calc("rose(kills) and kills > 3 or name == 'Bob'", v), "1");
  CHECK_EQ(calc("fell(car.speed) and was(car.speed) - car.speed > 60", v), "1");
  CHECK_EQ(calc("high(car.speed, 300) - low(car.speed, 300)", v), "80");
  CHECK_EQ(calc("became(flag)", v), "1");
  CHECK_EQ(calc("became(kills > 1)", v), "0");
  CHECK_EQ(calc("changed(name)", v), "0");
  CHECK_EQ(calc("not has(name, 'BO')", v), "0");
  CHECK_EQ(calc("starts(lower(name), 'bob')", v), "1");
  CHECK_EQ(calc("bit(bits, 2) and not bit(bits, 1)", v), "1");
  CHECK_EQ(calc("if(kills > 5, 'many', 'few')", v), "few");
  CHECK_EQ(calc("'Kill ' + kills", v), "Kill 3");
  CHECK_EQ(calc("number('12.5') + 1", v), "13.5");
  CHECK_EQ(calc("now", v), "5000");
  CHECK_EQ(calc("lap(83.44) + ' ' + lap(3683.44) + ' ' + lap(5)", v), "1:23.4 1:01:23.4 0:05.0");
}

TEST("packs: what the game hasn't said never counts as true") {
  Fake v;
  v.now_v = {{"kills", 3}};
  CHECK_EQ(calc("rose(kills)", v), "?");  // the first look: it isn't known what it was
  CHECK_EQ(calc("nothing > 1", v), "?");
  CHECK_EQ(calc("not nothing", v), "?");
  CHECK_EQ(calc("nothing or kills == 3", v), "1");
  CHECK_EQ(calc("nothing and kills == 4", v), "0");
  CHECK_EQ(calc("known(nothing)", v), "0");
  CHECK_EQ(calc("1 / 0", v), "?");
}

TEST("packs: a wrong rule says what's wrong, and never crashes") {
  Fake v;
  for (const char* bad : {"", "1 +", "(1", "kills >", "'open", "foo(1)", "was()", "min(1)", "1 2", "and", "high(kills + 1, 5)", "high(kills, 99999999)", "@", "a..b(", "if(1,2)"}) {
    std::string why;
    CHECK(!Expr::parse(bad, &why));
    CHECK(!why.empty());
  }
  CHECK(!Expr::parse(std::string(500, '('), nullptr));
  CHECK(!Expr::parse(std::string(5000, '1'), nullptr));
  std::string deep;
  for (int i = 0; i < 300; ++i) deep += "was(";
  CHECK(!Expr::parse(deep, nullptr));
  std::string why;
  CHECK_EQ(Template::parse("P{kills + 1}: {{x}}", &why).fill(v), "P: {x}");
  v.now_v["kills"] = 1;
  CHECK_EQ(Template::parse("P{kills + 1}: {{x}}", &why).fill(v), "P2: {x}");
  CHECK(Template::parse("a {b", &why).empty());
  CHECK(Template::parse("a } b", &why).empty());
}

static json small() {
  return json::parse(R"j({"schema": 2, "id": "test-game", "name": "Test", "version": 1, "runs": ["test.exe"],
    "from": {"api": {"kind": "http", "url": "http://127.0.0.1:1/x"}, "log": {"kind": "log", "files": ["{local}/x.log"], "time": "^\\[(\\d\\d):(\\d\\d):(\\d\\d)\\]"}, "net": {"kind": "udp", "port": 5000}},
    "vars": {"me": "", "kills": 0, "round": 0}, "ask": [{"name": "nick", "text": "Your name"}], "fresh": ["kills"],
    "reads": [
      {"as": "s", "of": "api", "take": {"on": "/match/on", "id": "/match/id", "clock": "/match/time", "hp": "/me/hp"}},
      {"as": "ev", "of": "api", "each": "/events", "id": "/n", "take": {"text": "/text"}},
      {"as": "car", "of": "net", "least": 8, "when": "kind == 3", "take": {"kind": ["u8", 0], "mine": ["u8", 1], "speed": ["f32", 4, {"each": 4, "at": "mine"}]}}
    ],
    "rules": [
      {"on": "log", "has": "Setting user", "line": "Setting user: (\\w+)", "old": true, "set": {"me": "$1"}},
      {"on": "log", "line": "%me% was slain by (.+)$", "mark": {"label": "Slain by {$1}", "high": true, "kind": "death"}},
      {"on": "log", "line": "^.{10} (\\w+) was slain by %me%$", "set": {"kills": "kills + 1"}, "mark": {"label": "Kill", "kind": "kill", "streak": {"ms": 5000, "2": "Double kill"}, "detail": {"who": "$1", "n": "kills + 1"}}},
      {"on": "s", "when": "became(s.hp <= 0)", "mark": {"label": "Died", "high": true}},
      {"on": "ev", "when": "has(ev.text, nick)", "mark": {"label": "{ev.text}"}},
      {"on": "car", "when": "high(car.speed, 500) - car.speed > 50", "gap_ms": 3000, "mark": {"label": "Crash", "high": "high(car.speed, 500) > 80", "back_ms": 100}},
      {"on": "log", "has": "Round", "line": "Round (\\d+) starts", "set": {"round": "number($1)"}, "sync": "round {$1}"}
    ],
    "match": {"playing": "s.on", "id": "{s.id}"},
    "clock": {"on": "s", "when": "s.on", "ms": "s.clock * 1000", "key": "{s.id}", "unique": true},
    "stats": {"kills": "kills"}})j");
}

TEST("packs: a pack is read, and a broken one says why") {
  std::string why;
  auto p = read_pack(small(), &why);
  CHECK_EQ(why, "");
  CHECK(p.has_value());
  auto broken = [&](const char* at, json v) {
    json j = small();
    j[json::json_pointer(at)] = std::move(v);
    std::string w;
    const bool bad = !read_pack(j, &w).has_value() && !w.empty();
    if (!bad) std::printf("    %s was fine\n", at);
    return bad;
  };
  CHECK(broken("/schema", 3));
  CHECK(broken("/id", "../evil"));
  CHECK(broken("/runs", json::array({"..\\x.exe"})));
  CHECK(broken("/from/api/kind", "shell"));
  CHECK(broken("/rules/0/line", "("));
  CHECK(broken("/rules/0/set", {{"unknown", "1"}}));
  CHECK(broken("/rules/3/when", "s.nothing > 1"));
  CHECK(broken("/rules/3/when", "$1 > 1"));
  CHECK(broken("/rules/3/on", "nobody"));
  CHECK(broken("/reads/2/take/speed", json::array({"f99", 1})));
  CHECK(broken("/reads/2/take/speed", json::array({"f32", -4})));
  CHECK(broken("/reads/0/take/on", "match"));
  CHECK(broken("/fresh", json::array({"nobody"})));
  CHECK(broken("/clock/key", ""));
  CHECK(!read_pack(std::string_view("not json"), &why).has_value());
}

TEST("packs: lines of a log become moments, at the time the line says") {
  Engine e(*read_pack(small(), nullptr), {}, 3600);
  const int64_t noon = 1'766'577'600'000;  // 24 December 2025, 12:00:00 UTC; 13:00 here
  e.line("log", "[12:00:00] Setting user: Bob", 0, noon, true);
  CHECK(!e.heard());
  e.line("log", "[13:00:10] Bob was slain by Zombie (big)", 20'500, noon + 10'500);
  e.line("log", "[13:00:20] Ann was slain by Bob", 33'000, noon + 23'000);   // written three seconds late
  e.line("log", "[13:00:22] Eve was slain by Bob", 33'000, noon + 23'000);
  e.line("log", "[13:00:22] Bobby was slain by Bobbert", 33'000, noon + 23'000);
  const auto m = e.take_marks();
  CHECK_EQ(joined(labels(m)), "Slain by Zombie (big) | Kill | Kill | Double kill");
  if (m.size() == 4) {
    CHECK_EQ(m[0].time_ms, 20'500);
    CHECK_EQ(m[0].weight, "high");
    CHECK_EQ(m[1].time_ms, 30'500);
    CHECK_EQ(m[2].detail["who"].get<std::string>(), "Eve");
    CHECK_EQ(m[2].detail["n"].get<int>(), 2);
    CHECK_EQ(m[3].weight, "high");
    CHECK(m[0].id != m[1].id);
  }
  CHECK_EQ(e.stats().dump(), R"({"kills":2})");
  CHECK(e.take_marks().empty());
}

TEST("packs: JSON from a game, every event once, and nothing from before") {
  Engine e(*read_pack(small(), nullptr), {{"nick", " Bob "}});
  auto say = [&](int64_t t, bool on, int hp, json events) {
    e.json("api", {{"match", {{"on", on}, {"id", "abc"}, {"time", t / 1000.0 - 2}}}, {"me", {{"hp", hp}}}, {"events", std::move(events)}}, t, 1'000'000 + t);
  };
  say(1000, false, 0, {{{"n", 1}, {"text", "old: Bob did it"}}});
  CHECK(!e.playing());
  CHECK_EQ(e.match_id(), "");
  say(2000, true, 100, {{{"n", 1}, {"text", "old: Bob did it"}}, {{"n", 2}, {"text", "Ann did it"}}, {{"n", 3}, {"text", "Bob did it"}}});
  CHECK(e.playing());
  say(3000, true, 0, {{{"n", 3}, {"text", "Bob did it"}}});
  say(4000, true, 0, json::array());
  say(5000, true, 50, {{{"n", 1}, {"text", "a new match: Bob again"}}});
  CHECK_EQ(joined(labels(e.take_marks())), "Bob did it | Died | a new match: Bob again");
  CHECK_EQ(e.match_id(), "abc");
  CHECK_EQ(e.shared().size(), 1u);
  if (!e.shared().empty()) CHECK_EQ(e.shared()[0].rec_ms, 2000);
}

TEST("packs: numbers out of a packet, and a jolt is a crash") {
  Engine e(*read_pack(small(), nullptr));
  auto send = [&](int64_t t, uint8_t kind, float speed, size_t size = 12) {
    uint8_t b[12] = {kind, 1};
    std::memcpy(b + 8, &speed, 4);
    e.bytes("net", {b, size}, t, t);
  };
  for (int i = 0; i < 20; ++i) send(i * 50, 3, 100);
  send(1000, 4, 0);   // another kind of packet
  send(1010, 3, 0, 6);  // cut off
  CHECK(e.take_marks().empty());
  send(1050, 3, 20);
  send(1100, 3, 10);  // still the same crash
  const auto m = e.take_marks();
  CHECK_EQ(joined(labels(m)), "Crash");
  if (!m.empty()) { CHECK_EQ(m[0].time_ms, 950); CHECK_EQ(m[0].weight, "high"); }
  CHECK_EQ(e.value("car.speed").text(), "10");
}

TEST("packs: me in a list of players, JSON in a text, and JSON in a log") {
  std::string why;
  const auto p = read_pack(std::string_view(R"j({"schema": 2, "id": "x", "name": "X", "version": 1, "runs": ["x.exe"],
    "from": {"api": {"kind": "tcp", "port": 5000, "inner": "Data"}, "log": {"kind": "log", "files": ["{local}/x"], "json": true}},
    "vars": {"me": "Bob", "seen": ""},
    "reads": [{"as": "s", "of": "api", "take": {"goals": "/Data/Players/[Name=%me%]/Goals", "third": "/Data/Players/2/Name", "count": "/Data/Players"}},
              {"as": "l", "of": "log", "take": {"id": "/match/id", "msg": "/match/msg"}}],
    "rules": [{"on": "s", "when": "rose(s.goals)", "mark": {"label": "Goal {s.goals} of {s.count}"}},
              {"on": "l", "in": "l.msg", "line": "^(\\w+) wins", "mark": {"label": "{$1} won {l.id}"}}]})j"), &why);
  CHECK_EQ(why, "");
  if (!p) return;
  Engine e(*p);
  auto say = [&](int goals) { e.json("api", {{"Event", "x"}, {"Data", json{{"Players", {{{"Name", "Ann"}, {"Goals", 7}}, {{"Name", "Bob"}, {"Goals", goals}}}}}.dump()}}, 0, 0); };
  say(0); say(1); say(1); say(2);
  CHECK(!e.value("s.third").known());
  e.line("log", R"(  {"match": {"id": "m1", "msg": "Ann wins again"}})", 0, 0);
  e.line("log", R"([Client] {"match": {"id": "m1", "msg": "Ann wins again"}})", 0, 0);
  CHECK_EQ(joined(labels(e.take_marks())), "Goal 1 of 2 | Goal 2 of 2 | Ann won m1");
}

TEST("packs: rubbish from a game does nothing bad") {
  Engine e(*read_pack(small(), nullptr), {{"nick", ".*("}});
  e.line("log", std::string(100'000, 'a'), 0, 0);
  e.line("log", "", 0, 0);
  e.line("log", "\xff\xfe\x00[99:99:99] Setting user: ((((", 0, 0);
  e.line("log", "Setting user: Bob", 0, 0);
  e.line("log", "Bob was slain by \xc3\x28", 0, 0);
  e.json("api", json::array({1, 2}), 0, 0);
  e.json("api", {{"match", 5}, {"events", {1, "x", nullptr}}, {"me", {{"hp", "x"}}}}, 0, 0);
  e.json("api", {{"events", 7}}, 0, 0);
  e.bytes("net", {}, 0, 0);
  const auto m = e.take_marks();
  CHECK_EQ(joined(labels(m)), "Slain by ?(");
  CHECK(!m.empty() && !m[0].label.empty());
}

TEST("packs: friends' recordings line up on what both of them saw") {
  // Ana's recording started 7 s before Bo's; Bo's clock is 9 s wrong.
  std::vector<SharedMoment> ana, bo;
  for (int r = 3; r < 30; ++r) ana.push_back({"round " + std::to_string(r), 100'000 + r * 60'000, 1'766'577'600 + r * 60});
  for (int r = 5; r < 25; ++r) bo.push_back({"round " + std::to_string(r), 93'000 + r * 60'000 + (r == 7 ? 900 : 0), 1'766'577'609 + r * 60});
  const std::string a = pack_match_key("test", "", ana), b = pack_match_key("test", "", bo);
  CHECK(a.size() < 700);
  CHECK(same_match(a, b));
  CHECK_EQ(shared_moment_offset(a, b).value_or(-1), 7000);
  CHECK_EQ(shared_moment_offset(b, a).value_or(1), -7000);
  // The same rounds of another match an hour later aren't the same match.
  auto later = bo;
  for (auto& m : later) m.unix_s += 3600;
  CHECK(!same_match(a, pack_match_key("test", "", later)));
  CHECK(!same_match(a, pack_match_key("other", "", bo)));
  // The world's only match "xyz": clocks don't matter. The clock alone is enough to know, not to line up.
  CHECK(same_match(pack_match_key("t", "xyz", {}), pack_match_key("t", "xyz", {{"goal 1", 5, 0}})));
  CHECK(!shared_moment_offset(pack_match_key("t", "xyz", {}), pack_match_key("t", "xyz", {})).has_value());
  CHECK_EQ(shared_moment_offset(pack_match_key("t", "", {{"goal 1", -500, 0}}), pack_match_key("t", "", {{"goal 1", 300, 0}})).value_or(0), -800);
  // An older server cuts long keys off: what's left still works, and is never wrong.
  for (size_t n = 0; n < 220; ++n) {
    const auto o = shared_moment_offset(a.substr(0, n), b);
    CHECK(!o || std::llabs(*o - 7000) < 1000);
  }
  CHECK(shared_moment_offset(a.substr(0, 200), b.substr(0, 200)).has_value());
  // An evening of 300 moments where the friend came an hour later: they still keep enough of the same ones.
  std::vector<SharedMoment> long_one, short_one;
  for (int i = 0; i < 300; ++i) long_one.push_back({"m" + std::to_string(i), i * 50'000, 0});
  for (int i = 90; i < 300; ++i) short_one.push_back({"m" + std::to_string(i), i * 50'000 - 4'500'000, 0});
  CHECK_EQ(shared_moment_offset(pack_match_key("t", "", long_one), pack_match_key("t", "", short_one)).value_or(0), 4'500'000);
  CHECK_EQ(pack_match_key("t", "", {}), "");
  for (const char* bad : {"pk1|", "pk1||", "pk1|x|;;;", "pk1|x|a:;b:zz!;c:1.;", "pk1|x|a:999999999999999999999;"}) CHECK(!same_match(bad, a));
}

// ---------------------------------------------------------------- the packs themselves

namespace {
std::string clock_of(int64_t ms) { return std::format("{}:{:02}.{}", ms / 60'000, ms / 1000 % 60, ms / 100 % 10); }
std::vector<uint8_t> unhex(const std::string& s) {
  std::vector<uint8_t> b;
  for (size_t i = 0; i + 1 < s.size(); i += 2) b.push_back((uint8_t)std::stoi(s.substr(i, 2), nullptr, 16));
  return b;
}
// Where the packs and their samples are: in the source, or next to the tests when they run on another PC.
std::filesystem::path near_tests(const char* in_source, const char* here) { std::error_code ec; return std::filesystem::is_directory(in_source, ec) ? in_source : here; }
std::filesystem::path packs_dir() { return near_tests(GL_PACKS_DIR, "tests/packs"); }
std::filesystem::path samples_dir() { return near_tests(GL_PACK_SAMPLES_DIR, "tests/samples"); }
std::vector<std::filesystem::path> pack_dirs() {
  std::vector<std::filesystem::path> v;
  std::error_code ec;
  for (auto& e : std::filesystem::directory_iterator(packs_dir(), ec)) if (e.is_directory()) v.push_back(e.path());
  std::sort(v.begin(), v.end());
  return v;
}
}  // namespace

// Every pack in packs/ plays its sample in tests/packs/<id>.json: what the game says, and the moments that should come of it.
TEST("packs: every pack in the store finds the moments in its sample") {
  CHECK(pack_dirs().size() >= 3);
  for (auto& dir : pack_dirs()) {
    const std::string id = dir.filename().string();
    const auto text = read_file(dir / "pack.json");
    std::string why;
    const auto p = text ? read_pack(std::string_view(*text), &why) : std::nullopt;
    if (!p) { gltest::fail(__FILE__, __LINE__, id + ": " + why); continue; }
    if (p->id != id) gltest::fail(__FILE__, __LINE__, id + " calls itself " + p->id);
    const auto sample = read_file(samples_dir() / (id + ".json"));
    if (!sample) { gltest::fail(__FILE__, __LINE__, id + " has no sample"); continue; }
    const auto s = json::parse(*sample, nullptr, false);
    if (s.is_discarded()) { gltest::fail(__FILE__, __LINE__, id + ": the sample is wrong"); continue; }
    std::map<std::string, std::string> answers;
    const json asked = s.value("answers", json::object());
    for (auto& [k, v] : asked.items()) answers[k] = v.get<std::string>();
    Engine e(*p, answers);
    const int64_t noon = 1'766'577'600'000;
    std::string got, want;
    for (auto& f : s["feed"]) {
      const int64_t t = f["t"];
      if (f.contains("line")) e.line(f["line"], f["text"].get<std::string>(), t, noon + t, f.value("old", false));
      else if (f.contains("json")) e.json(f["json"], f["data"], t, noon + t);
      else if (f.contains("bytes")) e.bytes(f["bytes"], unhex(f["hex"]), t, noon + t);
      for (auto& m : e.take_marks()) got += "\n      " + clock_of(m.time_ms) + " " + m.label + (m.weight == "high" ? " !" : "");
    }
    for (auto& m : s["marks"]) want += "\n      " + m.get<std::string>();
    if (got != want) gltest::fail(__FILE__, __LINE__, id + ":" + got + "\n    should be:" + want);
    if (s.contains("stats") && e.stats() != s["stats"]) gltest::fail(__FILE__, __LINE__, id + ": stats are " + e.stats().dump() + ", should be " + s["stats"].dump());
    if (s.contains("shared") && e.shared().size() != s["shared"].get<size_t>()) {
      std::string all;
      for (auto& m : e.shared()) all += "\n      " + clock_of(m.rec_ms) + " " + m.key;
      gltest::fail(__FILE__, __LINE__, std::format("{}: {} shared moments, should be {}:{}", id, e.shared().size(), s["shared"].get<int>(), all));
    }
    if (s.contains("match") && e.match_id() != s["match"].get<std::string>()) gltest::fail(__FILE__, __LINE__, id + ": the match is " + e.match_id());
    if (p->after.empty() && !e.heard()) gltest::fail(__FILE__, __LINE__, id + " heard nothing");
  }
}

// ---------------------------------------------------------------- files, streams, switches

TEST("packs: places, and no way out of them") {
  const Places p = places_for_game("/games/rocketleague/Binaries/Win64/RocketLeague.exe", {{"local", "/home/l"}});
  CHECK_EQ(place_file("{game2}/TAGame/Config/A.ini", p)->generic_string(), "/games/rocketleague/TAGame/Config/A.ini");
  CHECK_EQ(place_file("{local}/x/y.ini", p)->generic_string(), "/home/l/x/y.ini");
  CHECK(!place_file("{documents}/x.ini", p));  // not on this PC
  for (const char* bad : {"", "x.ini", "/etc/x.ini", "{home}/x.ini", "{local}", "{local}/", "{local}x.ini", "{local}/../x.ini", "{local}/a/..", "{local}/C:/x.ini", "{local}/a\\b.ini", "{local}/*.ini", "{local}//x"})
    if (wrong_path(bad, false).empty()) gltest::fail(__FILE__, __LINE__, std::string("allowed: ") + bad);
  CHECK_EQ(wrong_path("{local}/*/x?.log", true), "");
  CHECK(!places_for_game("/x.exe", {}).contains("game"));  // not a whole drive
}

TEST("packs: a log is followed while the game writes it, from one file to the next") {
  const auto d = std::filesystem::temp_directory_path() / ("gl-tail-" + gl::random_hex(6));
  std::filesystem::create_directories(d / "Logs" / "log_1");
  auto write = [&](const std::string& f, const std::string& t, bool more = true) { std::ofstream(d / "Logs" / f, more ? std::ios::app | std::ios::binary : std::ios::trunc | std::ios::binary) << t; };
  write("log_1/a application.log", "one\r\ntwo\nthr");
  write("log_1/a other.log", "no\n");
  LogTail t({"{game}/Logs/log_*/*application*.log"}, {{"game", d}});
  std::string got;
  auto poll = [&] { got.clear(); t.poll([&](std::string_view l, bool old) { got += (old ? "-" : "+") + std::string(l) + " "; }); return got; };
  CHECK_EQ(poll(), "-one -two ");
  write("log_1/a application.log", "ee\nfour\n");
  CHECK_EQ(poll(), "+three +four ");
  CHECK_EQ(poll(), "");
  write("log_1/a application.log", "new\n", false);  // the game started its log again
  CHECK_EQ(poll(), "+new ");
  // UTF-16, and nothing there at first.
  LogTail w({"{game}/Logs/wide.txt"}, {{"game", d}});
  w.poll([&](std::string_view, bool) { gltest::fail(__FILE__, __LINE__, "nothing yet"); });
  std::string b = "\xFF\xFE";
  for (char c : std::string("caf\xE9\r\nx\n")) { b += c; b += '\0'; }
  std::ofstream(d / "Logs" / "wide.txt", std::ios::binary) << b;
  LogTail w2({"{game}/Logs/wide.txt"}, {{"game", d}});
  got.clear();
  w2.poll([&](std::string_view l, bool old) { got += (old ? "-" : "+") + std::string(l) + " "; });
  CHECK_EQ(got, "-caf\xC3\xA9 -x ");
  std::filesystem::remove_all(d);
}

TEST("packs: a stream of JSON is cut into whole ones") {
  JsonStream s;
  std::string got;
  auto feed = [&](std::string_view b) { s.feed(b, [&](std::string_view j) { got += "[" + std::string(j) + "]"; }); };
  const std::string all = R"({"a":"}{\"","b":{"c":1}}{"d":2}  xx {"e":[{"f":"\\"}]})";
  feed(all);
  const std::string want = got;
  CHECK_EQ(got, R"([{"a":"}{\"","b":{"c":1}}][{"d":2}][{"e":[{"f":"\\"}]}])");
  for (size_t step : {1u, 2u, 7u}) {
    got.clear();
    for (size_t i = 0; i < all.size(); i += step) feed(std::string_view(all).substr(i, step));
    CHECK_EQ(got, want);
  }
}

TEST("packs: iRacing's own description of its memory") {
  std::vector<uint8_t> m(112 + 3 * 144 + 2 * 64);
  auto put = [&](size_t at, auto v) { std::memcpy(m.data() + at, &v, sizeof v); };
  const int at = 112 + 3 * 144;
  put(0, 2); put(4, 1); put(24, 3); put(28, 112); put(32, 2); put(36, 64);
  put(48, 10); put(52, at); put(64, 11); put(68, at + 64);  // the second one is newer
  auto var = [&](int i, int type, int off, const char* n) { put(112 + i * 144, type); put(116 + i * 144, off); std::strcpy((char*)m.data() + 128 + i * 144, n); };
  var(0, 5, 0, "SessionTime"); var(1, 1, 8, "IsOnTrack"); var(2, 4, 12, "Speed");
  put(at + 64, 12.5); m[at + 64 + 8] = 1; put(at + 64 + 12, 40.0f);
  const auto j = irsdk_json(m);
  CHECK(j.has_value());
  if (j) CHECK_EQ(j->dump(), R"({"IsOnTrack":true,"SessionTime":12.5,"Speed":40.0})");
  put(4, 0);
  CHECK(!irsdk_json(m));
  put(4, 1); put(28, 2'000'000'000);  // rubbish never reads outside
  CHECK(!irsdk_json(m));
  CHECK(!irsdk_json({}));
}

TEST("packs: switching things on in a game's own files, and back") {
  CHECK_EQ(ini_set("[A]\r\nx=1\r\n\r\n[Power]\r\nLogLevel = 0\r\n\r\n[B]\r\ny=2\r\n", "power", {{"LogLevel", "1"}, {"FilePrinting", "true"}}),
           "[A]\r\nx=1\r\n\r\n[Power]\r\nLogLevel=1\r\nFilePrinting=true\r\n\r\n[B]\r\ny=2\r\n");
  CHECK_EQ(ini_set("", "S", {{"a", "1"}}), "[S]\na=1\n");
  CHECK_EQ(ini_set("[T]\nb=1", "S", {{"a", "1"}}), "[T]\nb=1\n\n[S]\na=1\n");
  CHECK_EQ(ini_set("[S]\nb=1", "S", {{"a", "1"}}), "[S]\nb=1\na=1\n");
  CHECK_EQ(xml_set(R"(<x><!-- <udp enabled="no" /> --><custom_udp enabled="false"/><udp enabled="false" extradata="0" ip='1.2.3.4' /></x>)", {"udp", "motion"}, {{"enabled", "true"}, {"extradata", "3"}, {"ip", "127.0.0.1"}, {"port", "20777"}}).value_or("nothing"),
           R"(<x><!-- <udp enabled="no" /> --><custom_udp enabled="false"/><udp enabled="true" extradata="3" ip='127.0.0.1' port="20777" /></x>)");
  CHECK_EQ(xml_set("<motion ip=\"dbox\"/>", {"udp", "motion"}, {{"ip", "127.0.0.1"}}).value_or("nothing"), "<motion ip=\"127.0.0.1\"/>");
  CHECK(!xml_set("<motion_platform/>", {"udp", "motion"}, {{"ip", "1"}}));

  const auto d = std::filesystem::temp_directory_path() / ("gl-setup-" + gl::random_hex(6));
  std::filesystem::create_directories(d / "cfg");
  const Places places = {{"game", d}};
  std::ofstream(d / "a.ini", std::ios::binary) << "[S]\nx=0\n";
  const json ini = {{"kind", "ini"}, {"file", "{game}/a.ini"}, {"section", "S"}, {"set", {{"x", "1"}}}};
  const json own = {{"kind", "file"}, {"file", "{game}/cfg/gsi/b.cfg"}, {"text", "\"Lobby Tapes\" {token} {token}"}};
  CHECK(apply_setup(ini, places, "T").what == SetupResult::Done);
  CHECK(apply_setup(ini, places, "T").what == SetupResult::Already);
  CHECK(apply_setup(own, places, "T").what == SetupResult::Done);
  CHECK_EQ(read_file(d / "a.ini").value_or(""), "[S]\nx=1\n");
  CHECK_EQ(read_file(d / "cfg" / "gsi" / "b.cfg").value_or(""), "\"Lobby Tapes\" T T");
  undo_setup(ini, places, "T");
  undo_setup(own, places, "T");
  CHECK_EQ(read_file(d / "a.ini").value_or(""), "[S]\nx=0\n");
  CHECK(!std::filesystem::exists(d / "cfg" / "gsi" / "b.cfg") && !std::filesystem::exists(d / "a.ini.before-lobby-tapes"));
  // Not there, not ours to make, or not allowed at all.
  CHECK(apply_setup({{"kind", "file"}, {"file", "{game}/no/no/b.cfg"}, {"text", "x"}}, places, "T").what == SetupResult::NotThere);
  CHECK(apply_setup({{"kind", "xml"}, {"file", "{game}/no.xml"}, {"tag", {"udp"}}, {"set", {{"a", "1"}}}}, places, "T").what == SetupResult::NotThere);
  for (const char* f : {"{game}/x.exe", "{game}/x.dll", "{game}/x.bat", "{game}/x", "{game}/../x.ini", "C:/x.ini"})
    CHECK(apply_setup({{"kind", "file"}, {"file", f}, {"text", "x"}}, places, "T").what == SetupResult::Failed);
  // An add-on of ours: copied from next to the app, taken away again, and only the ones there are.
  std::filesystem::create_directories(d / "app");
  std::ofstream(d / "app" / "LobbyTapesTruck.dll", std::ios::binary) << "MZ";
  const json add = {{"kind", "add_on"}, {"name", "truck"}};
  const Places with_app = {{"game", d / "cfg"}, {"app", d / "app"}};
  CHECK(apply_setup(add, places, "T").what == SetupResult::NotThere);
  CHECK(apply_setup(add, with_app, "T").what == SetupResult::Done);
  CHECK(apply_setup(add, with_app, "T").what == SetupResult::Already);
  CHECK_EQ(read_file(d / "cfg" / "plugins" / "LobbyTapesTruck.dll").value_or(""), "MZ");
  undo_setup(add, with_app, "T");
  CHECK(!std::filesystem::exists(d / "cfg" / "plugins" / "LobbyTapesTruck.dll"));
  CHECK(!wrong_setup({{"kind", "add_on"}, {"name", "../x"}}).empty());
  CHECK(!wrong_path("{app}/x.txt", false).empty());
  std::filesystem::remove_all(d);
}

// ---------------------------------------------------------------- replays

namespace {
std::string u32_text(uint32_t n) { return std::string(reinterpret_cast<const char*>(&n), 4); }
std::string tanks_file(const std::vector<std::string>& parts) {
  std::string f = u32_text(0x11343212) + u32_text((uint32_t)parts.size());
  for (auto& p : parts) f += u32_text((uint32_t)p.size()) + p;
  return f + "and then the battle itself";
}
std::string told(const std::vector<ReplayEvent>& v, int64_t end) {
  std::string o;
  for (auto& e : v) o += std::format("{} {} ", (e.unix_ms - end) / 1000, e.what.value("event", ""));
  return o;
}
}  // namespace

TEST("packs: a Heroes of the Storm replay (a made-up match)") {
  const auto file = read_file(samples_dir() / "made-up.StormReplay");
  CHECK(file.has_value());
  if (!file) return;
  const int64_t end = 1'766'577'600'000;
  const auto r = read_replay("storm", *file, "C:\\Heroes of the Storm\\Accounts\\77\\2-Hero-1-1000\\Replays\\Multiplayer\\x.StormReplay", end, 0);
  CHECK(r.has_value());
  if (!r) return;
  CHECK_EQ(told(*r, end), "-261 start -200 death -100 death 0 death 0 end ");
  const json &kill = (*r)[1].what, &mine = (*r)[2].what, &other = (*r)[3].what;
  CHECK(kill["by_me"] == true && kill["mine"] == false && kill["victim"] == "Ann" && kill["victim_hero"] == "Jaina" && kill["killers"] == 2);
  CHECK(mine["mine"] == true && mine["by_me"] == false && other["by_me"] == false);
  CHECK(r->back().what["won"] == true && r->back().what["map"] == "Cursed Hollow" && r->back().what["hero"] == "Muradin");
  // Zoë, on her own PC: another view of the same match.
  const auto z = read_replay("storm", *file, "/Accounts/78/2-Hero-1-1002/Replays/x", end + 1500, 0);
  CHECK(z && (*z)[1].what["by_me"] == true && (*z)[3].what["by_me"] == true && (*z)[1].what["id"] == kill["id"] && (*z)[1].what["me"] == "Zo\xC3\xAB");
  // Whoever it was: no guesses.
  const auto n = read_replay("storm", *file, "x.StormReplay", end, 0);
  CHECK(n && !(*n)[1].what.contains("by_me") && !n->back().what.contains("won"));
  for (size_t cut : {0u, 3u, 500u, 1030u, 1100u, 1700u}) CHECK(!read_replay("storm", file->substr(0, cut), "x", end, 0));
}

TEST("packs: World of Tanks and World of Warships replays") {
  const int64_t written = *parse_utc_iso("2026-12-24T19:20:00Z");
  const std::string about = R"({"playerName": "Bob", "mapDisplayName": "Prokhorovka", "playerVehicle": "ussr-T-34", "dateTime": "24.12.2026 20:15:31"})";
  const std::string result = R"([{"arenaUniqueID": 123456789012345678, "common": {"winnerTeam": 1, "duration": 200}, "personal": {"avatar": {"x": 1}, "1234": {"damageDealt": 2550, "kills": 4, "team": 1, "deathReason": -1}}}, {}, {}])";
  const auto r = read_replay("tanks", tanks_file({about, result}), "x", written, 3600);  // their clock is an hour ahead of UTC
  CHECK(r && r->size() == 2);
  if (!r) return;
  CHECK_EQ(told(*r, written), "-269 start -24 end ");
  const json& e = (*r)[1].what;
  CHECK(e["won"] == true && e["draw"] == false && e["kills"] == 4 && e["damage"] == 2550 && e["survived"] == true && e["id"] == "123456789012345678" && (*r)[0].what["map"] == "Prokhorovka");
  const auto left = read_replay("tanks", tanks_file({about}), "x", written, 3600);  // left before it was over
  CHECK(left && !(*left)[1].what.contains("won") && (*left)[1].unix_ms == written);
  CHECK(!read_replay("tanks", tanks_file({"{}"}), "x", written, 0));
  CHECK(!read_replay("tanks", tanks_file({about}).substr(0, 60), "x", written, 0));
  CHECK(!read_replay("tanks", "", "x", written, 0));
  CHECK(!read_replay("chess", "x", "x", written, 0));
}

// ---------------------------------------------------------------- the store's list

TEST("packs: the store's list has every pack, and finds them") {
  const auto text = read_file(packs_dir() / "index.json");
  const auto x = read_index(text.value_or(""));
  CHECK(x.has_value());
  if (!x) return;
  CHECK_EQ(x->packs.size(), pack_dirs().size());  // else: tools/make-pack-index.py
  for (auto& p : x->packs) {
    const auto f = read_file(packs_dir() / p.id / "pack.json").value_or("");
    const auto full = read_pack(std::string_view(f), nullptr);
    if ((int64_t)f.size() != p.size || !full || full->version != p.version || full->name != p.name) gltest::fail(__FILE__, __LINE__, p.id + ": run tools/make-pack-index.py");
    if (full && (p.needs == StorePack::Steps) != !full->guide.empty()) gltest::fail(__FILE__, __LINE__, p.id + ": the guide");
  }
  auto first = [&](const char* typed) { const auto v = search(x->packs, typed); return v.empty() ? std::string("nothing") : v[0]->id; };
  CHECK_EQ(search(x->packs, "").size(), x->packs.size());
  CHECK_EQ(first("minec"), "minecraft");
  CHECK_EQ(first("MINECRAFT "), "minecraft");
  CHECK_EQ(first("csgo"), "counter-strike-global-offensive");
  CHECK_EQ(first("counterstrike"), "counter-strike-global-offensive");
  CHECK_EQ(first("rally"), "dirt-rally");
  CHECK_EQ(first("poe2"), "path-of-exile-2");
  CHECK_EQ(first("exile 2"), "path-of-exile-2");
  CHECK_EQ(first("wow"), "world-of-warcraft");
  CHECK_EQ(first("neotokyo"), "neotokyo");
  CHECK_EQ(first("war thunder"), "war-thunder");
  CHECK_EQ(first("solitaire"), "nothing");

  auto game = [&](const char* exe, const char* title, const char* name) { const auto* p = for_game(x->packs, exe, title, name); return p ? p->id : std::string("nothing"); };
  CHECK_EQ(game("javaw.exe", "Minecraft 1.21.4 - Singleplayer", ""), "minecraft");
  CHECK_EQ(game("javaw.exe", "Some other program", "OpenJDK"), "nothing");
  CHECK_EQ(game("HL2.exe", "Team Fortress 2 - Direct3D 9", ""), "team-fortress-2");
  CHECK_EQ(game("hl2.exe", "HALF-LIFE 2", "Half-Life 2"), "nothing");
  CHECK_EQ(game("hl2.exe", "", "Half-Life 2: Deathmatch"), "half-life-2-deathmatch");
  CHECK_EQ(game("rocketleague.exe", "", ""), "rocket-league");

  CHECK(!read_index("[]"));
  CHECK(!read_index(R"({"schema": 2, "packs": []})"));
  CHECK_EQ(read_index(R"({"schema": 1, "serial": 3, "packs": [{"id": "../x", "name": "x"}, 5]})")->packs.size(), 0u);
}
