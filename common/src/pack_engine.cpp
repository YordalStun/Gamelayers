#include "gl/pack_engine.h"
#include "gl/pack_io.h"
#include "gl/pack_replay.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <set>
#include "gl/util.h"

namespace gl::packs {

using nlohmann::json;

namespace {
// Reads a pack's JSON and says in plain words what's wrong with it.
struct Reader {
  std::string why;
  bool bad(const std::string& m) { if (why.empty()) why = m; return false; }
  std::string text(const json& j, const char* k, size_t max = 400) {
    const auto it = j.find(k);
    if (it == j.end()) return {};
    if (!it->is_string()) { bad(std::format("\"{}\" has to be a text", k)); return {}; }
    auto s = it->get<std::string>();
    if (s.size() > max) bad(std::format("\"{}\" is too long", k));
    return s;
  }
  int64_t whole(const json& j, const char* k, int64_t lo, int64_t hi, int64_t otherwise = 0) {
    const auto it = j.find(k);
    if (it == j.end()) return otherwise;
    if (!it->is_number_integer() || it->get<int64_t>() < lo || it->get<int64_t>() > hi) { bad(std::format("\"{}\" has to be a whole number, {} to {}", k, lo, hi)); return otherwise; }
    return it->get<int64_t>();
  }
  bool flag(const json& j, const char* k) {
    const auto it = j.find(k);
    if (it == j.end()) return false;
    if (!it->is_boolean()) { bad(std::format("\"{}\" has to be true or false", k)); return false; }
    return it->get<bool>();
  }
  Expr expr(const json& j) {
    if (j.is_boolean()) return Expr::parse(j.get<bool>() ? "true" : "false", nullptr);
    if (j.is_number()) return Expr::parse(std::format("{}", j.get<double>()), nullptr);
    if (!j.is_string()) { bad("a rule has to be a text"); return {}; }
    std::string w;
    Expr e = Expr::parse(j.get<std::string>(), &w);
    if (!e) bad(w);
    return e;
  }
  Expr expr(const json& j, const char* k) { return j.contains(k) ? expr(j[k]) : Expr(); }
  Template tmpl(const json& j, const char* k) {
    std::string w;
    const auto s = text(j, k);
    if (s.empty()) return {};
    Template t = Template::parse(s, &w);
    if (!w.empty()) bad(w);
    return t;
  }
};

bool good_id(const std::string& s) {
  return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}
bool good_name(const std::string& s) {
  return !s.empty() && s.size() <= 40 && std::isalpha((unsigned char)s[0]) && std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_'; });
}

int type_size(const std::string& t, int* letters = nullptr) {
  if (t == "u8" || t == "i8") return 1;
  if (t == "u16" || t == "i16") return 2;
  if (t == "u32" || t == "i32" || t == "f32") return 4;
  if (t == "u64" || t == "f64") return 8;
  const bool wide = t.rfind("wstr", 0) == 0;
  if (!wide && t.rfind("str", 0) != 0) return 0;
  const int n = std::atoi(t.c_str() + (wide ? 4 : 3));
  if (n < 1 || n > 1024) return 0;
  if (letters) *letters = n;
  return wide ? 2 * n : n;
}

std::string utf8(char32_t c) {
  std::string s;
  if (c < 0x80) s += (char)c;
  else if (c < 0x800) s += (char)(0xC0 | c >> 6), s += (char)(0x80 | (c & 63));
  else if (c < 0x10000) s += (char)(0xE0 | c >> 12), s += (char)(0x80 | (c >> 6 & 63)), s += (char)(0x80 | (c & 63));
  else s += (char)(0xF0 | c >> 18), s += (char)(0x80 | (c >> 12 & 63)), s += (char)(0x80 | (c >> 6 & 63)), s += (char)(0x80 | (c & 63));
  return s;
}

Val decode(const std::string& t, std::span<const uint8_t> b, int64_t at) {
  int letters = 0;
  const int size = type_size(t, &letters);
  if (!size || at < 0 || (uint64_t)at + (uint64_t)size > b.size()) return {};
  const uint8_t* p = b.data() + at;
  auto as = [&]<typename T>(T v) -> Val {
    std::memcpy(&v, p, sizeof v);  // little endian, like every PC
    const double d = (double)v;
    return std::isfinite(d) ? Val(d) : Val();
  };
  if (t == "u8") return as(uint8_t{});
  if (t == "i8") return as(int8_t{});
  if (t == "u16") return as(uint16_t{});
  if (t == "i16") return as(int16_t{});
  if (t == "u32") return as(uint32_t{});
  if (t == "i32") return as(int32_t{});
  if (t == "f32") return as(float{});
  if (t == "f64") return as(double{});
  if (t == "u64") return as(uint64_t{});
  std::string s;
  if (t[0] == 's') {
    for (int i = 0; i < letters && p[i]; ++i) s += (char)p[i];
    return Val(safe_utf8(s));
  }
  for (int i = 0; i < letters; ++i) {
    char32_t c = p[2 * i] | p[2 * i + 1] << 8;
    if (!c) break;
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < letters) {
      const char32_t d = p[2 * i + 2] | p[2 * i + 3] << 8;
      if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); ++i; }
    }
    s += utf8(c >= 0xD800 && c < 0xE000 ? 0xFFFD : c);
  }
  return Val(s);
}

Val from_json(const json& j) {  // what a rule sees of it
  if (j.is_boolean()) return Val(j.get<bool>());
  if (j.is_number()) { const double d = j.get<double>(); return std::isfinite(d) ? Val(d) : Val(); }
  if (j.is_string()) { auto s = j.get<std::string>(); return Val(s.size() > 2000 ? s.substr(0, 2000) : s); }
  if (j.is_array()) return Val((double)j.size());  // a list counts as how many are in it
  return {};
}

// "/a/b~1c/[name=%me%]/0" -> its pieces. Nothing if it's wrong.
std::optional<std::vector<std::string>> pieces(const std::string& ptr) {
  std::vector<std::string> v;
  if (ptr.empty()) return v;
  if (ptr[0] != '/') return std::nullopt;
  for (size_t i = 1; i <= ptr.size();) {
    const size_t e = std::min(ptr.find('/', i), ptr.size());
    std::string p = ptr.substr(i, e - i), o;
    for (size_t k = 0; k < p.size(); ++k) {
      if (p[k] != '~') { o += p[k]; continue; }
      if (k + 1 >= p.size() || (p[k + 1] != '0' && p[k + 1] != '1')) return std::nullopt;
      o += p[++k] == '0' ? '~' : '/';
    }
    if (o.size() > 1 && o.front() == '[' && (o.back() != ']' || o.find('=') == std::string::npos)) return std::nullopt;
    v.push_back(std::move(o));
    i = e + 1;
  }
  return v;
}
bool good_pointer(const std::string& s) { return pieces(s).has_value(); }

std::string escaped(const std::string& s) {
  std::string o;
  for (char c : s) { if (std::strchr("\\^$.|?*+()[]{}/-", c) && c) o += '\\'; o += c; }
  return o;
}

std::string base36(int64_t v) {
  const bool neg = v < 0;
  uint64_t u = neg ? (uint64_t)-v : (uint64_t)v;
  std::string s;
  do s += "0123456789abcdefghijklmnopqrstuvwxyz"[u % 36]; while (u /= 36);
  if (neg) s += '-';
  std::reverse(s.begin(), s.end());
  return s;
}
std::optional<int64_t> from36(std::string_view s) {
  if (s.empty() || s.size() > 11) return std::nullopt;
  const bool neg = s[0] == '-';
  if (neg) s.remove_prefix(1);
  if (s.empty()) return std::nullopt;
  int64_t v = 0;
  for (char c : s) {
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : -1;
    if (d < 0) return std::nullopt;
    v = v * 36 + d;
  }
  return neg ? -v : v;
}
std::string short_hash(const std::string& s) {  // FNV-1a, the same on every PC
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
  std::string t = base36((int64_t)(h % 78364164096ull));  // 36^7
  return std::string(7 - std::min<size_t>(7, t.size()), '0') + t;
}
}  // namespace

// ---------------------------------------------------------------- the file

std::optional<Pack2> read_pack(std::string_view text, std::string* why) {
  if (text.size() > 1'000'000) { if (why) *why = "the file is too big"; return std::nullopt; }
  const auto j = json::parse(text, nullptr, false, true);
  if (j.is_discarded()) { if (why) *why = "it isn't proper JSON"; return std::nullopt; }
  return read_pack(j, why);
}

static bool read_all(const json& j, Pack2& p, Reader& r) {
  if (!j.is_object() || r.whole(j, "schema", 0, 99) != 2) return r.bad("it isn't a pack for this app (schema 2)");
  p.id = r.text(j, "id", 40);
  p.name = r.text(j, "name", 80);
  p.tells = r.text(j, "tells");
  p.note = r.text(j, "note");
  p.version = (int)r.whole(j, "version", 1, 100'000);
  p.min_build = (int)r.whole(j, "min_build", 0, 1'000'000);
  if (!good_id(p.id)) return r.bad("\"id\" is small letters, numbers and -");
  if (p.name.empty() || !p.version) return r.bad("\"name\" and \"version\" are needed");
  for (auto& x : j.value("runs", json::array())) {
    Program g{x.is_string() ? x.get<std::string>() : r.text(x, "exe", 100), x.is_object() ? r.text(x, "title", 100) : std::string()};
    if (g.exe.size() < 5 || to_lower(g.exe.substr(g.exe.size() - 4)) != ".exe" || g.exe.find_first_of("\\/:") != std::string::npos) return r.bad("\"runs\" needs names like game.exe");
    p.runs.push_back(g);
  }
  if (p.runs.empty()) return r.bad("\"runs\" is empty: which program is the game?");

  const json from = j.value("from", json::object());
  if (!from.is_object() || from.empty()) return r.bad("\"from\" is empty: where does the game say what happens?");
  for (auto& [name, s] : from.items()) {
    if (!good_name(name) || !s.is_object()) return r.bad("\"from\" has a wrong name: " + name);
    const auto kind = r.text(s, "kind", 20);
    static const std::set<std::string> kinds = {"log", "http", "tcp", "udp", "memory", "irsdk", "http_in", "replay", "after"};
    if (!kinds.contains(kind)) return r.bad("there's no \"" + kind + "\" to read from");
    p.from[name] = s;
    if (const auto re = r.text(s, "time"); !re.empty()) p.log_time[name] = {re, r.flag(s, "utc"), r.flag(s, "running")};
    r.text(s, "inner", 40);
    r.flag(s, "json");
    r.flag(s, "make");
    const int64_t port = r.whole(s, "port", 0, 65'535), every = r.whole(s, "every_ms", 0, 60'000);
    if (every && every < 10) return r.bad(name + ": \"every_ms\" is too often");
    if ((kind == "tcp" || kind == "udp" || kind == "http_in") && port < 1024) return r.bad(name + " needs a \"port\"");
    // Only this PC is ever asked.
    if (kind == "http" && r.text(s, "url").rfind("http://127.0.0.1:", 0) != 0) return r.bad(name + " needs a \"url\" that starts with http://127.0.0.1:");
    if (kind == "memory" && (r.text(s, "name", 80).empty() || r.whole(s, "size", 0, 4'000'000) < 1)) return r.bad(name + " needs a \"name\" and a \"size\"");
    if (kind == "replay" && !knows_replay(r.text(s, "format", 20))) return r.bad(name + ": nobody can read that \"format\" of replay");
    // Not from the game: a website that knows the match afterwards. Only ones the app knows, never an address in a pack.
    if (kind == "after") {
      if (r.text(s, "service", 40) != "deadlock-api") return r.bad(name + ": nobody knows that \"service\"");
      if (from.size() != 1) return r.bad("\"after\" goes on its own");
      const auto n = s.find("server_s");
      if (n != s.end() && (!n->is_number() || n->get<double>() < 0 || n->get<double>() > 600)) return r.bad("\"server_s\" is a number of seconds");
      p.after = "deadlock-api";
    }
    if (kind == "log" || kind == "replay") {
      if (!s.contains("files") || !s["files"].is_array() || s["files"].empty()) return r.bad(name + " needs \"files\"");
      for (auto& f : s["files"]) if (const auto w = f.is_string() ? wrong_path(f.get<std::string>(), true) : "a file is a text"; !w.empty()) return r.bad(name + ": " + w);
    }
  }

  const json names = j.value("names", json::object());
  if (!names.is_object()) return r.bad("\"names\" is wrong");
  for (auto& [n, t] : names.items()) {
    if (!t.is_string()) return r.bad("\"names\" is a list of texts");
    p.names[n] = t.get<std::string>();
  }
  const json vars = j.value("vars", json::object());
  if (!vars.is_object()) return r.bad("\"vars\" is wrong");
  for (auto& [name, v] : vars.items()) {
    if (!good_name(name)) return r.bad("a wrong name in \"vars\": " + name);
    p.vars[name] = from_json(v);
  }
  for (auto& a : j.value("ask", json::array())) {
    Pack2::Ask q{r.text(a, "name", 40), r.text(a, "text", 200)};
    if (!good_name(q.name) || q.text.empty()) return r.bad("\"ask\" needs a name and a text");
    p.vars.emplace(q.name, Val());
    p.ask.push_back(q);
  }
  for (auto& f : j.value("fresh", json::array())) {
    if (!f.is_string() || !p.vars.contains(f.get<std::string>())) return r.bad("\"fresh\" has a name that isn't in \"vars\"");
    p.fresh.push_back(f.get<std::string>());
  }

  for (auto& x : j.value("reads", json::array())) {
    Read d;
    d.as = r.text(x, "as", 40);
    d.of = r.text(x, "of", 40);
    d.each = r.text(x, "each");
    d.id = r.text(x, "id");
    d.least = (size_t)r.whole(x, "least", 0, 1'000'000);
    d.when = r.expr(x, "when");
    if (!good_name(d.as)) return r.bad("a read needs a name (\"as\")");
    if (!p.from.contains(d.of)) return r.bad(d.as + " reads from \"" + d.of + "\", which isn't in \"from\"");
    if (!good_pointer(d.each) || !good_pointer(d.id)) return r.bad(d.as + ": \"each\" and \"id\" look like /this/there");
    const auto kind = p.from[d.of]["kind"].get<std::string>();
    const bool raw = (kind == "udp" && !p.from[d.of].value("json", false)) || kind == "memory";
    const json take = x.value("take", json::object());
    if (!take.is_object() || take.empty()) return r.bad(d.as + " takes nothing");
    for (auto& [name, how] : take.items()) {
      Take t;
      t.name = name;
      if (!good_name(name)) return r.bad(d.as + ": a wrong name: " + name);
      if (raw) {
        if (!how.is_array() || how.size() < 2 || how.size() > 3 || !how[0].is_string() || !how[1].is_number_integer() || !type_size(how[0].get<std::string>()) || how[1].get<int64_t>() < 0 || how[1].get<int64_t>() > 10'000'000)
          return r.bad(d.as + "." + name + " has to be like [\"f32\", 12]");
        t.type = how[0].get<std::string>();
        t.offset = how[1].get<int64_t>();
        if (how.size() == 3) {
          t.stride = r.whole(how[2], "each", 1, 1'000'000);
          t.at = r.expr(how[2], "at");
          if (!t.stride || !t.at) return r.bad(d.as + "." + name + ": \"each\" and \"at\" are needed");
        }
      } else {
        if (!how.is_string()) return r.bad(d.as + "." + name + " has to be like \"/player/speed\"");
        t.pointer = how.get<std::string>();
        if (!good_pointer(t.pointer)) return r.bad(d.as + "." + name + " has to be like \"/player/speed\"");
      }
      d.take.push_back(std::move(t));
    }
    // Plain ones first: the others may say which of many with them.
    std::stable_sort(d.take.begin(), d.take.end(), [](auto& a, auto& b) { return !a.at && b.at; });
    p.reads.push_back(std::move(d));
  }

  auto read_index = [&](const std::string& name) {
    for (size_t i = 0; i < p.reads.size(); ++i) if (p.reads[i].as == name) return (int)i;
    return -1;
  };
  for (auto& x : j.value("rules", json::array())) {
    if (!x.is_object()) return r.bad("a rule is wrong");
    Rule u;
    const auto on = r.text(x, "on", 40);
    u.on = read_index(on);
    if (u.on < 0) {
      if (!p.from.contains(on) || p.from[on]["kind"] != "log") return r.bad("a rule is on \"" + on + "\", which isn't there");
      u.log = on;
    }
    u.in = r.text(x, "in", 80);
    u.has = r.text(x, "has");
    u.line = r.text(x, "line", 1000);
    u.any_case = r.flag(x, "any_case");
    u.old = r.flag(x, "old");
    u.when = r.expr(x, "when");
    u.gap_ms = r.whole(x, "gap_ms", 0, 3'600'000);
    u.sync = r.tmpl(x, "sync");
    u.sync_unique = r.flag(x, "unique");
    if (!u.log.empty() && u.has.empty() && u.line.empty()) return r.bad("a rule on a log needs \"has\" or \"line\"");
    if (u.log.empty() && u.in.empty() != (u.has.empty() && u.line.empty())) return r.bad("\"in\" says which value \"has\" and \"line\" look at");
    if (!u.log.empty() && !u.in.empty()) return r.bad("\"in\" isn't for logs");
    if (!u.line.empty()) {
      try { std::regex(u.line, std::regex::ECMAScript); } catch (const std::exception&) { return r.bad("this pattern is wrong: " + u.line); }
    }
    const json set = x.value("set", json::object());
    if (!set.is_object()) return r.bad("\"set\" is wrong");
    for (auto& [name, e] : set.items()) {
      if (!p.vars.contains(name)) return r.bad("\"set\" has " + name + ", which isn't in \"vars\"");
      u.set.push_back({name, r.expr(e)});
    }
    if (const auto m = x.find("mark"); m != x.end()) {
      MarkRule k;
      if (!m->is_object()) return r.bad("\"mark\" is wrong");
      k.label = r.tmpl(*m, "label");
      if (k.label.empty()) return r.bad("a mark needs a label");
      k.high = r.expr(*m, "high");
      k.kind = r.text(*m, "kind", 20);
      k.back_ms = r.whole(*m, "back_ms", 0, 60'000);
      const json det = m->value("detail", json::object());
      if (!det.is_object()) return r.bad("\"detail\" is wrong");
      for (auto& [name, e] : det.items()) k.detail.push_back({name, r.expr(e)});
      if (const auto s = m->find("streak"); s != m->end()) {
        k.streak_ms = r.whole(*s, "ms", 500, 120'000);
        for (auto& [n, l] : s->items()) if (n != "ms") {
          if (std::atoi(n.c_str()) < 2 || !l.is_string()) return r.bad("\"streak\" is like {\"ms\": 10000, \"2\": \"Double kill\"}");
          k.streak[std::atoi(n.c_str())] = l.get<std::string>();
        }
        if (!k.streak_ms) return r.bad("\"streak\" needs \"ms\"");
      }
      u.mark = std::move(k);
    }
    if (!u.mark && u.set.empty() && u.sync.empty()) return r.bad("a rule does nothing");
    p.rules.push_back(std::move(u));
  }
  if (p.rules.empty() && p.after.empty()) return r.bad("there are no rules");

  if (const auto m = j.find("match"); m != j.end()) {
    p.playing = r.expr(*m, "playing");
    p.match_id = r.tmpl(*m, "id");
    p.split = r.flag(*m, "split");
  }
  if (const auto c = j.find("clock"); c != j.end()) {
    p.clock_on = read_index(r.text(*c, "on", 40));
    p.clock_when = r.expr(*c, "when");
    p.clock_ms = r.expr(*c, "ms");
    p.clock_key = r.tmpl(*c, "key");
    p.clock_unique = r.flag(*c, "unique");
    if (p.clock_on < 0 || !p.clock_ms || p.clock_key.empty()) return r.bad("\"clock\" needs \"on\", \"ms\" and \"key\"");
  }
  const json stats = j.value("stats", json::object());
  if (!stats.is_object()) return r.bad("\"stats\" is wrong");
  for (auto& [name, e] : stats.items()) p.stats.push_back({name, r.expr(e)});
  for (auto& s : j.value("setup", json::array())) {
    if (const auto w = wrong_setup(s); !w.empty()) return r.bad("\"setup\": " + w);
    p.setup.push_back(s);
  }
  if (const auto g = j.find("guide"); g != j.end()) {
    p.guide_link = r.text(*g, "link");
    if (!p.guide_link.empty() && p.guide_link.rfind("https://", 0) != 0) return r.bad("the guide's link has to start with https://");
    for (auto& s : g->value("steps", json::array())) {
      GuideStep step{r.text(s, "text"), r.text(s, "copy", 200), r.text(s, "shot", 40), s.value("draw", json())};
      if (step.text.empty()) return r.bad("a step of the guide has no text");
      if (!step.draw.is_null()) {
        bool good = step.draw.is_object() && step.draw.value("title", json()).is_string() && step.draw.value("rows", json()).is_array();
        if (good) for (auto& row : step.draw["rows"]) good = good && row.is_array() && row.size() >= 2 && row.size() <= 3 && row[0].is_string() && row[1].is_string();
        if (good) for (auto& t : step.draw.value("tabs", json::array())) good = good && t.is_string();
        if (!good) return r.bad("the picture of a step is wrong");
      }
      p.guide.push_back(std::move(step));
    }
  }

  // Every name in a rule has to be something that's read or remembered.
  auto known = [&](const Expr& e, bool in_line) {
    for (auto& n : e.names()) {
      if (n[0] == '$') { if (!in_line) return r.bad(n + " only works in a rule with \"line\""); continue; }
      if (p.vars.contains(n)) continue;
      const size_t dot = n.find('.');
      const int k = dot == std::string::npos ? -1 : read_index(n.substr(0, dot));
      if (k < 0 || std::none_of(p.reads[(size_t)k].take.begin(), p.reads[(size_t)k].take.end(), [&](auto& t) { return t.name == n.substr(dot + 1); }))
        return r.bad("nobody knows what \"" + n + "\" is");
    }
    return true;
  };
  auto known_t = [&](const Template& t, bool in_line) { for (auto& [s, e] : t.parts()) if (e && !known(e, in_line)) return false; return true; };
  for (auto& u : p.rules) {
    const bool l = !u.line.empty();
    if (!known(u.when, l) || !known_t(u.sync, l)) return false;
    if (!u.in.empty()) {
      std::string w;
      const Expr e = Expr::parse(u.in, &w);
      if (!e || e.names() != std::vector<std::string>{u.in}) return r.bad("\"in\" has to be one name, like ev.text");
      if (!known(e, false)) return false;
    }
    for (auto& [n, e] : u.set) if (!known(e, l)) return false;
    if (u.mark) {
      if (!known_t(u.mark->label, l) || !known(u.mark->high, l)) return false;
      for (auto& [n, e] : u.mark->detail) if (!known(e, l)) return false;
    }
  }
  for (auto& [n, e] : p.stats) if (!known(e, false)) return false;
  // Inside a read its own values go by their short names.
  for (auto& d : p.reads) {
    auto own = [&](const Expr& e) {
      for (auto& n : e.names())
        if (!p.vars.contains(n) && std::none_of(d.take.begin(), d.take.end(), [&](auto& t) { return t.name == n && !t.at; }) && n.find('.') == std::string::npos)
          return r.bad(d.as + ": nobody knows what \"" + n + "\" is");
      return true;
    };
    if (!own(d.when)) return false;
    for (auto& t : d.take) if (!own(t.at)) return false;
  }
  return known(p.playing, false) && known_t(p.match_id, false) && known(p.clock_when, false) && known(p.clock_ms, false) && known_t(p.clock_key, false) && r.why.empty();
}

std::optional<Pack2> read_pack(const json& j, std::string* why) {
  Pack2 p;
  Reader r;
  bool ok = false;
  try { ok = read_all(j, p, r); } catch (const std::exception& e) { r.bad(e.what()); }
  if (ok && r.why.empty()) return p;
  if (why) *why = r.why.empty() ? "it's wrong" : r.why;
  return std::nullopt;
}

// ---------------------------------------------------------------- lining up friends' recordings

std::string pack_match_key(const std::string& pack, const std::string& match_id, const std::vector<SharedMoment>& moments) {
  if (match_id.empty() && moments.empty()) return {};
  std::string k = "pk1|" + pack + "|";
  if (!match_id.empty()) k += short_hash("match " + match_id) + ";";
  constexpr size_t kMost = 24;
  std::vector<std::pair<std::string, const SharedMoment*>> all;
  for (auto& m : moments) all.push_back({short_hash(m.key), &m});
  std::stable_sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.first < b.first; });
  if (all.size() > kMost) all.resize(kMost);
  for (auto& [h, m] : all) k += h + ":" + base36(m->rec_ms) + (m->unix_s ? "." + base36(m->unix_s) : "") + ";";
  return k;
}

std::optional<PackKey> parse_pack_key(const std::string& key) {
  if (key.rfind("pk1|", 0) != 0) return std::nullopt;
  const size_t bar = key.find('|', 4);
  if (bar == std::string::npos) return std::nullopt;
  PackKey k;
  k.pack = key.substr(4, bar - 4);
  // Only whole ones: an older server cuts long keys off.
  for (size_t i = bar + 1, e; (e = key.find(';', i)) != std::string::npos; i = e + 1) {
    const std::string part = key.substr(i, e - i);
    PackKey::At a;
    const size_t c = part.find(':');
    a.key = part.substr(0, c);
    if (c != std::string::npos) {
      const size_t dot = part.find('.', c);
      a.rec_ms = from36(std::string_view(part).substr(c + 1, dot == std::string::npos ? std::string::npos : dot - c - 1));
      if (dot != std::string::npos) a.unix_s = from36(std::string_view(part).substr(dot + 1)).value_or(0);
      if (!a.rec_ms || (dot != std::string::npos && !a.unix_s)) continue;
    }
    k.at.push_back(a);
  }
  return k;
}

static std::vector<int64_t> common_offsets(const PackKey& a, const PackKey& b, bool* same) {
  std::vector<int64_t> off;
  *same = false;
  if (a.pack != b.pack) return off;
  for (auto& x : a.at) for (auto& y : b.at) {
    if (x.key != y.key || (x.unix_s != 0) != (y.unix_s != 0)) continue;
    // "Round 3 on Mirage" happens all day: only when it was at about the same time.
    if (x.unix_s && std::llabs(x.unix_s - y.unix_s) > 20) continue;
    *same = true;
    if (x.rec_ms && y.rec_ms) off.push_back(*x.rec_ms - *y.rec_ms);
  }
  return off;
}
bool same_pack_match(const PackKey& a, const PackKey& b) { bool same; common_offsets(a, b, &same); return same; }
std::optional<int64_t> pack_offset(const PackKey& mine, const PackKey& theirs) {
  bool same;
  auto off = common_offsets(mine, theirs, &same);
  if (off.empty()) return std::nullopt;
  std::nth_element(off.begin(), off.begin() + (ptrdiff_t)(off.size() / 2), off.end());  // the middle one: a late one doesn't matter
  return off[off.size() / 2];
}

// ---------------------------------------------------------------- the engine

Engine::Engine(Pack2 p, std::map<std::string, std::string> answers, int utc_offset_s) : p_(std::move(p)), utc_offset_s_(utc_offset_s) {
  vars_ = p_.vars;
  for (auto& a : p_.ask) if (auto it = answers.find(a.name); it != answers.end() && !trim(it->second).empty()) vars_[a.name] = Val(trim(it->second));
  patterns_.resize(p_.rules.size());
  last_mark_.assign(p_.rules.size(), INT64_MIN / 2);
  auto look = [&](const Expr& e) { for (auto& [n, ms] : e.looks_back()) keep_[n] = std::max(keep_[n], ms); };
  for (auto& u : p_.rules) {
    look(u.when);
    for (auto& [n, e] : u.set) look(e);
    if (u.mark) {
      look(u.mark->high);
      for (auto& [t, e] : u.mark->label.parts()) look(e);
      for (auto& [n, e] : u.mark->detail) look(e);
    }
  }
  look(p_.playing);
  for (auto& [name, t] : p_.log_time) {
    try { times_.emplace(name, std::regex(t.re, std::regex::ECMAScript | std::regex::optimize)); } catch (const std::exception&) {}
  }
}

Val Engine::get(const std::string& name, bool before) const {
  if (name[0] == '$') {
    const int k = std::atoi(name.c_str() + 1);
    return k >= 1 && k < (int)groups_.size() ? Val(groups_[(size_t)k]) : Val();
  }
  if (auto v = vars_.find(name); v != vars_.end()) return v->second;
  const auto& m = before ? before_ : now_;
  const auto it = m.find(name);
  return it == m.end() ? Val() : it->second;
}

Val Engine::most(const std::string& name, double ms, bool high) const {
  const auto it = past_.find(name);
  if (it == past_.end()) return {};
  Val best;
  for (auto& [t, v] : it->second) {
    if ((double)(rec_ms_ - t) > ms) continue;
    if (!best.known() || (high ? v > best.n : v < best.n)) best = Val(v);
  }
  return best;
}

void Engine::sample(size_t read, std::map<std::string, Val> values) {
  const Read& d = p_.reads[read];
  if (d.when) {
    struct Own : Values {
      const Engine& e; const std::map<std::string, Val>& v;
      Own(const Engine& a, const std::map<std::string, Val>& b) : e(a), v(b) {}
      Val get(const std::string& n, bool before) const override { auto it = v.find(n); return it != v.end() ? it->second : static_cast<const Values&>(e).get(n, before); }
      Val most(const std::string&, double, bool) const override { return {}; }
      double now() const override { return (double)e.rec_ms_; }
      std::string called(const std::string& t) const override { return e.called(t); }
    } own(*this, values);
    if (!d.when.yes(own)) return;
  }
  if (!old_) heard_ = true;
  for (auto& t : d.take) {
    const std::string full = d.as + "." + t.name;
    before_[full] = now_[full];
    now_[full] = values[t.name];
    if (auto k = keep_.find(full); k != keep_.end() && now_[full].kind == Val::Num) {
      auto& q = past_[full];
      if (!q.empty() && q.back().first > rec_ms_) q.clear();
      q.push_back({rec_ms_, now_[full].n});
      while (q.size() > 1 && (double)(rec_ms_ - q.front().first) > k->second) q.pop_front();
    }
  }
  look_who_plays();
  run((int)read, {}, {}, old_);
}

const nlohmann::json* Engine::find(const nlohmann::json& j, const std::string& pointer) const {
  const auto way = pieces(pointer);
  if (!way) return nullptr;
  const nlohmann::json* at = &j;
  for (const std::string& p : *way) {
    if (at->is_object()) {
      const auto it = at->find(p);
      if (it == at->end()) return nullptr;
      at = &*it;
    } else if (at->is_array()) {
      if (p.size() > 1 && p.front() == '[') {
        const size_t eq = p.find('=');
        const std::string key = p.substr(1, eq - 1);
        std::string want = p.substr(eq + 1, p.size() - eq - 2);
        if (want.size() > 2 && want.front() == '%' && want.back() == '%') {
          const auto v = vars_.find(want.substr(1, want.size() - 2));
          if (v == vars_.end() || v->second.text().empty()) return nullptr;
          want = v->second.text();
        }
        const auto it = std::find_if(at->begin(), at->end(), [&](auto& x) { return x.is_object() && x.contains(key) && from_json(x[key]).text() == want; });
        if (it == at->end()) return nullptr;
        at = &*it;
      } else {
        const bool number = !p.empty() && p.size() < 6 && std::all_of(p.begin(), p.end(), [](char c) { return c >= '0' && c <= '9'; });
        const size_t k = number ? (size_t)std::atoi(p.c_str()) : at->size();
        if (k >= at->size()) return nullptr;
        at = &(*at)[k];
      }
    } else return nullptr;
  }
  return at;
}

void Engine::json(const std::string& source, const nlohmann::json& in, int64_t rec_ms, int64_t unix_ms, bool old) {
  old_ = old;
  rec_ms_ = rec_ms;
  unix_ms_ = unix_ms;
  // Some games put JSON in a text inside their JSON.
  nlohmann::json open;
  const nlohmann::json* use = &in;
  if (const auto f = p_.from.find(source); f != p_.from.end() && f->second.contains("inner") && in.is_object()) {
    const auto key = f->second["inner"].get<std::string>();
    if (const auto it = in.find(key); it != in.end() && it->is_string()) {
      auto x = nlohmann::json::parse(it->get<std::string>(), nullptr, false);
      if (!x.is_discarded()) { open = in; open[key] = std::move(x); use = &open; }
    }
  }
  const nlohmann::json& j = *use;
  for (size_t i = 0; i < p_.reads.size(); ++i) {
    const Read& d = p_.reads[i];
    if (d.of != source) continue;
    auto one = [&](const nlohmann::json& x) {
      std::map<std::string, Val> v;
      for (auto& t : d.take) if (const auto* p = find(x, t.pointer)) v[t.name] = from_json(*p);
      sample(i, std::move(v));
    };
    if (d.each.empty()) { one(j); continue; }
    const auto* list = find(j, d.each);
    if (!list || !list->is_array()) continue;
    // Every item once. The ones that are there the first time are from before.
    const bool first = !last_id_.contains(i);
    double last = first ? -1 : last_id_[i], top = -1;
    auto id_of = [&](size_t k) -> double {
      if (d.id.empty()) return (double)k;
      const auto* p = find((*list)[k], d.id);
      return p && p->is_number() ? p->get<double>() : -1;
    };
    for (size_t k = 0; k < list->size(); ++k) top = std::max(top, id_of(k));
    if (d.id.empty() ? (double)list->size() - 1 < last : !list->empty() && top < last) last = -1;  // it started counting again
    if (!first) for (size_t k = 0; k < list->size(); ++k) if (id_of(k) > last) one((*list)[k]);
    last_id_[i] = list->empty() && !d.id.empty() ? last : top;
    heard_ = true;
  }
  after();
}

void Engine::bytes(const std::string& source, std::span<const uint8_t> b, int64_t rec_ms, int64_t unix_ms) {
  old_ = false;
  rec_ms_ = rec_ms;
  unix_ms_ = unix_ms;
  for (size_t i = 0; i < p_.reads.size(); ++i) {
    const Read& d = p_.reads[i];
    if (d.of != source || b.size() < d.least) continue;
    std::map<std::string, Val> v;
    struct Own : Values {
      const Engine& e; const std::map<std::string, Val>& v;
      Own(const Engine& a, const std::map<std::string, Val>& c) : e(a), v(c) {}
      Val get(const std::string& n, bool before) const override { auto it = v.find(n); return it != v.end() ? it->second : static_cast<const Values&>(e).get(n, before); }
      Val most(const std::string&, double, bool) const override { return {}; }
      double now() const override { return 0; }
    } own(*this, v);
    for (auto& t : d.take) {
      int64_t at = t.offset;
      if (t.at) {
        const Val k = t.at.eval(own);
        if (k.kind != Val::Num || k.n < 0 || k.n > 100'000) continue;
        at += t.stride * (int64_t)k.n;
      }
      v[t.name] = decode(t.type, b, at);
    }
    sample(i, std::move(v));
  }
  after();
}

void Engine::line(const std::string& source, std::string_view text, int64_t rec_ms, int64_t unix_ms, bool old) {
  while (!text.empty() && (text.back() == '\r' || text.back() == '\n')) text.remove_suffix(1);
  rec_ms_ = rec_ms;
  unix_ms_ = unix_ms;
  log_json(source, text, old);
  // Patterns can fall over very long lines.
  if (text.size() > 1500) text = text.substr(0, 1500);
  // The game writes its log in one go now and then: the line says when it really was.
  if (auto t = times_.find(source); t != times_.end() && !old) {
    std::cmatch m;
    if (std::regex_search(text.data(), text.data() + std::min<size_t>(text.size(), 80), m, t->second) && m.size() >= 2 && p_.log_time[source].running) {
      // Seconds since the game started. It's written late, never early: the earliest zero is the closest.
      const int64_t said = (int64_t)(std::strtod(m[1].str().c_str(), nullptr) * 1000);
      const auto [z, first] = zero_.try_emplace(source, unix_ms - said);
      if (!first) z->second = std::min(z->second, unix_ms - said);
      const int64_t ago = unix_ms - said - z->second;
      if (ago >= 0 && ago < 10 * 60'000) { rec_ms_ = std::max<int64_t>(0, rec_ms - ago); unix_ms_ = unix_ms - ago; }
    } else if (!m.empty() && m.size() >= 4) {
      auto num = [&](size_t k) { return k < m.size() && m[k].matched ? (int64_t)std::strtoll(m[k].str().c_str(), nullptr, 10) : 0; };
      int64_t frac = 0;
      if (m.size() > 4 && m[4].matched) { std::string f = m[4].str().substr(0, 3); f.resize(3, '0'); frac = std::strtoll(f.c_str(), nullptr, 10); }
      const int64_t said = ((num(1) * 60 + num(2)) * 60 + num(3)) * 1000 + frac, day = 86'400'000;
      const int64_t clock = ((unix_ms + (p_.log_time[source].utc ? 0 : utc_offset_s_ * 1000ll)) % day + day) % day;
      int64_t ago = ((clock - said) % day + day) % day;
      if (m.size() <= 4) ago = std::max<int64_t>(0, ago - 500);  // whole seconds: half a second either way
      if (ago < 10 * 60'000) {
        rec_ms_ = std::max<int64_t>(0, rec_ms - ago);
        unix_ms_ = unix_ms - ago;
      }
    }
  }
  if (!old) heard_ = true;
  run(-1, source, text, old);
  after();
}

void Engine::log_json(const std::string& source, std::string_view text, bool old) {
  const auto f = p_.from.find(source);
  if (f == p_.from.end() || !f->second.value("json", false) || text.size() > 4'000'000) return;
  const size_t a = text.find('{');
  if (a == std::string_view::npos || text.substr(0, a).find_first_not_of(" \t") != std::string_view::npos) return;
  if (const auto j = nlohmann::json::parse(text.substr(a), nullptr, false); j.is_object()) json(source, j, rec_ms_, unix_ms_, old);
}

const std::regex* Engine::regex_for(size_t rule) {
  const Rule& u = p_.rules[rule];
  std::string text = u.line;
  // %me% is what "me" is now, letter for letter.
  for (size_t a = text.find('%'); a != std::string::npos;) {
    const size_t b = text.find('%', a + 1);
    if (b == std::string::npos) break;
    const auto v = vars_.find(text.substr(a + 1, b - a - 1));
    if (v == vars_.end()) { a = b; continue; }
    if (!v->second.known() || v->second.text().empty()) return nullptr;  // not known yet: nothing to look for
    const std::string in = escaped(v->second.text());
    text.replace(a, b - a + 1, in);
    a = text.find('%', a + in.size());
  }
  auto& c = patterns_[rule];
  if (c.text != text || !c.re) {
    c.text = text;
    try { c.re.emplace(text, u.any_case ? std::regex::ECMAScript | std::regex::icase : std::regex::ECMAScript); } catch (const std::exception&) { c.re.reset(); }
  }
  return c.re ? &*c.re : nullptr;
}

void Engine::run(int read, const std::string& log, std::string_view text, bool old) {
  for (size_t i = 0; i < p_.rules.size(); ++i) {
    const Rule& u = p_.rules[i];
    if (u.on != read || u.log != log || (old && !u.old)) continue;
    groups_.clear();
    std::string value;
    if (!u.in.empty()) text = value = get(u.in, false).text();
    if (value.size() > 1500) text = value = value.substr(0, 1500);
    if (read < 0 || !u.in.empty()) {
      if (!u.has.empty() && text.find(u.has) == std::string_view::npos) continue;
      if (!u.line.empty()) {
        const std::regex* re = regex_for(i);
        std::cmatch m;
        bool hit = false;
        try { hit = re && std::regex_search(text.data(), text.data() + text.size(), m, *re); } catch (const std::exception&) {}
        if (!hit) continue;
        for (auto& g : m) groups_.push_back(safe_utf8(g.str()));
      }
    }
    if (u.when && !u.when.yes(*this)) continue;
    apply(i, old);
  }
  groups_.clear();
}

void Engine::apply(size_t i, bool old) {
  const Rule& u = p_.rules[i];
  if (!old && u.gap_ms && rec_ms_ - last_mark_[i] < u.gap_ms) return;
  if (u.mark && !old) {
    const MarkRule& k = *u.mark;
    Marker m;
    m.source = MarkerSource::Api;
    m.time_ms = std::max<int64_t>(0, rec_ms_ - k.back_ms);
    m.label = trim(k.label.fill(*this));
    if (m.label.size() > 80) m.label = safe_utf8(m.label.substr(0, 80));
    m.weight = k.high.yes(*this) ? "high" : "normal";
    if (!k.kind.empty()) m.detail["kind"] = k.kind;
    for (auto& [n, e] : k.detail) {
      const Val v = e.eval(*this);
      if (v.kind == Val::Num) m.detail[n] = std::fabs(v.n - std::round(v.n)) < 1e-9 && std::fabs(v.n) < 1e15 ? nlohmann::json((int64_t)std::llround(v.n)) : nlohmann::json(v.n);
      else if (v.kind == Val::Str) m.detail[n] = v.s;
    }
    auto put = [&](Marker x) {
      if (x.label.empty()) return;
      x.id = std::format("pk_{:04}", next_id_++);
      marks_.push_back(std::move(x));
    };
    put(m);
    if (k.streak_ms) {
      auto& [n, last] = streaks_[k.kind.empty() ? std::to_string(i) : k.kind];
      n = n && m.time_ms - last <= k.streak_ms ? n + 1 : 1;
      last = m.time_ms;
      if (auto s = k.streak.find(n); s != k.streak.end()) {
        Marker w = m;
        w.label = s->second;
        w.weight = "high";
        put(w);
      }
    }
  }
  last_mark_[i] = rec_ms_;
  if (!old && !u.sync.empty() && u.sync.all_known(*this) && shared_.size() < 400) {
    const std::string key = u.sync.fill(*this);
    const bool have = std::any_of(shared_.begin(), shared_.end(), [&](auto& s) { return s.key == key && (u.sync_unique || std::llabs(s.unix_s - unix_ms_ / 1000) < 25); });
    if (!have) shared_.push_back({key, rec_ms_, u.sync_unique ? 0 : unix_ms_ / 1000});
  }
  // All of them see how it was before this rule.
  std::vector<std::pair<std::string, Val>> to;
  for (auto& [n, e] : u.set) to.push_back({n, e.eval(*this)});
  for (auto& [n, v] : to) vars_[n] = v;
}

// A match begins: the counters start again, before anything in it counts.
void Engine::look_who_plays() {
  if (!p_.playing) return;
  const bool on = p_.playing.yes(*this);
  if (on && was_playing_ && !*was_playing_)
    for (auto& f : p_.fresh) vars_[f] = p_.vars[f];
  was_playing_ = on;
}

void Engine::after() {
  look_who_plays();
  if (!p_.match_id.empty() && (!p_.playing || was_playing_.value_or(false)) && p_.match_id.all_known(*this))
    if (const auto id = p_.match_id.fill(*this); !id.empty()) match_id_ = id;
  // Where the game's own clock stood at zero, on this recording. The first good look at it counts.
  if (p_.clock_on >= 0 && (!p_.clock_when || p_.clock_when.yes(*this)) && p_.clock_key.all_known(*this)) {
    const Val ms = p_.clock_ms.eval(*this);
    if (ms.kind == Val::Num) {
      const std::string key = "clock " + p_.clock_key.fill(*this);
      const int64_t since = (int64_t)std::llround(ms.n), zero = rec_ms_ - since, began = p_.clock_unique ? 0 : (unix_ms_ - since) / 1000;
      const auto it = std::find_if(shared_.begin(), shared_.end(), [&](auto& s) { return s.key == key && std::llabs(s.unix_s - began) < 60; });
      if (it == shared_.end()) { if (shared_.size() < 400) shared_.push_back({key, zero, began}); }
      else it->rec_ms = std::min(it->rec_ms, zero);  // a report can come late, never early
    }
  }
}

std::vector<Marker> Engine::take_marks() { return std::exchange(marks_, {}); }

bool Engine::playing() const { return !p_.playing || was_playing_.value_or(false); }

nlohmann::json Engine::stats() const {
  nlohmann::json j = nlohmann::json::object();
  for (auto& [n, e] : p_.stats) {
    const Val v = e.eval(*this);
    if (v.kind == Val::Num) j[n] = std::fabs(v.n - std::round(v.n)) < 1e-9 && std::fabs(v.n) < 1e15 ? nlohmann::json((int64_t)std::llround(v.n)) : nlohmann::json(v.n);
    else if (v.kind == Val::Str && !v.s.empty()) j[n] = v.s;
  }
  return j;
}

}  // namespace gl::packs
