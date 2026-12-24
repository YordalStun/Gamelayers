#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include "gl/match.h"
#include "gl/pack_engine.h"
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
    "from": {"api": {"kind": "http", "url": "http://127.0.0.1:1/x"}, "log": {"kind": "log", "file": "x.log", "time": "^\\[(\\d\\d):(\\d\\d):(\\d\\d)\\]"}, "net": {"kind": "udp", "port": 1000}},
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
    "from": {"api": {"kind": "tcp", "port": 5, "inner": "Data"}, "log": {"kind": "log", "file": "x", "json": true}},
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
std::vector<std::filesystem::path> pack_dirs() {
  std::vector<std::filesystem::path> v;
  std::error_code ec;
  for (auto& e : std::filesystem::directory_iterator(GL_PACKS_DIR, ec)) if (e.is_directory()) v.push_back(e.path());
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
    const auto sample = read_file(std::filesystem::path(GL_PACK_SAMPLES_DIR) / (id + ".json"));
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
    if (!e.heard()) gltest::fail(__FILE__, __LINE__, id + " heard nothing");
  }
}
