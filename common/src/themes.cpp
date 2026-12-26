#include "gl/themes.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include "gl/util.h"
#include <nlohmann/json.hpp>

namespace gl::themes {
using nlohmann::json;
namespace {

bool plain_name(const std::string& s, bool dots) {  // it becomes a folder or a file on this PC
  if (s.empty() || s.size() > 60 || s.front() == '.' || s.front() == '-') return false;
  return std::all_of(s.begin(), s.end(), [&](unsigned char c) { return (std::isalnum(c) && !std::isupper(c)) || c == '-' || (dots && c == '.'); }) && s.find("..") == std::string::npos;
}

bool colour(const json& j, const char* name, uint32_t* out) {
  const auto i = j.find(name);
  if (i == j.end()) return true;  // left out: the app's own
  if (!i->is_string()) return false;
  const auto s = i->get<std::string>();
  if (s.size() != 7 || s[0] != '#' || !std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return std::isxdigit(c); })) return false;
  *out = (uint32_t)std::stoul(s.substr(1), nullptr, 16);
  return true;
}

std::string text(const json& j, const char* name, size_t most) {
  const auto i = j.find(name);
  return i != j.end() && i->is_string() ? safe_utf8(i->get<std::string>()).substr(0, most) : std::string();
}
int64_t number(const json& j, const char* name) {
  const auto i = j.find(name);
  return i != j.end() && i->is_number_integer() ? i->get<int64_t>() : 0;
}

std::optional<File> file(const json& x) {
  File one{text(x, "name", 60), text(x, "sha256", 64), number(x, "size")};
  if (!plain_name(one.name, true) || one.sha256.size() != 64 || one.size <= 0 || one.size > (100ll << 20)) return std::nullopt;
  return one;
}

bool numbers(const json& a, size_t want, float least, float most, std::vector<float>* out) {
  if (!a.is_array() || (want && a.size() != want) || a.size() > 1000) return false;
  for (auto& v : a) {
    if (!v.is_number()) return false;
    const float f = v.get<float>();
    if (!std::isfinite(f) || f < least || f > most) return false;
    out->push_back(f);
  }
  return true;
}

bool place(const std::string& s) { return std::find(kPlaces.begin(), kPlaces.end(), s) != kPlaces.end(); }

std::optional<Move> read_move(const json& j) {
  if (!j.is_object()) return std::nullopt;
  Move m;
  m.from = text(j, "from", 20), m.to = text(j, "to", 20);
  auto f = file(j);
  if (!f || !place(m.from) || !place(m.to) || m.from == m.to) return std::nullopt;
  m.file = std::move(*f);
  if (const auto s = j.find("sound"); s != j.end() && s->is_object())
    if (auto one = file(*s)) m.sound = std::move(*one);
  if (const auto g = j.find("grows"); g != j.end()) m.grows = g->is_boolean() && g->get<bool>();
  for (auto [name, to] : {std::pair{"leaving", &m.leaving}, {"coming", &m.coming}})
    if (const auto a = j.find(name); a != j.end()) {
      if (!a->is_array() || a->size() > 1000) return std::nullopt;
      for (auto& p : *a) {
        std::vector<float> v;
        if (!numbers(p, 5, -20, 20, &v) || v[0] < 0.01f) return std::nullopt;
        to->push_back({v[0], v[1], v[2], v[3], v[4]});
      }
    }
  if (const auto a = j.find("covered"); a != j.end() && !numbers(*a, 0, 0, 1, &m.covered)) return std::nullopt;
  return m;
}

std::optional<Theme> read(const json& j) {
  if (!j.is_object()) return std::nullopt;
  Theme t;
  t.id = text(j, "id", 60), t.name = text(j, "name", 60), t.line = text(j, "line", 120);
  t.version = (int)number(j, "version"), t.min_build = (int)number(j, "min_build");
  if (!plain_name(t.id, false) || t.id == "low" || t.name.empty() || t.version < 1) return std::nullopt;
  if (const auto c = j.find("colours"); c != j.end()) {
    if (!c->is_object()) return std::nullopt;
    auto& o = t.colours;
    const std::pair<const char*, uint32_t*> all[] = {{"night", &o.night}, {"panel", &o.panel}, {"panel2", &o.panel2}, {"text", &o.text}, {"muted", &o.muted}, {"accent", &o.accent},
                                                     {"accent2", &o.accent2}, {"from", &o.from}, {"to", &o.to}, {"edge", &o.edge}, {"well", &o.well}, {"notch", &o.notch}};
    for (auto& [name, to] : all) if (!colour(*c, name, to)) return std::nullopt;
  }
  const auto f = j.find("files");
  if (f == j.end() || !f->is_array()) return std::nullopt;
  for (auto& x : *f) {
    auto one = file(x);
    if (!one) return std::nullopt;
    t.files.push_back(std::move(*one));
  }
  if (const auto m = j.find("moves"); m != j.end() && m->is_array())
    for (auto& x : *m)
      if (auto one = read_move(x); one && !t.move(one->from, one->to)) t.moves.push_back(std::move(*one));  // one it can't read: that change just fades
  if (const auto l = j.find("sounds"); l != j.end() && l->is_array())
    for (auto& x : *l)
      if (auto one = x.is_object() ? file(x) : std::nullopt; one && place(text(x, "place", 20)))
        if (const auto p = text(x, "place", 20); std::none_of(t.sounds.begin(), t.sounds.end(), [&](auto& o) { return o.place == p; })) t.sounds.push_back({p, std::move(*one)});
  if (!t.file("library.jpg")) return std::nullopt;  // there has to be something to show
  return t;
}

}  // namespace

int64_t Theme::size() const {
  int64_t n = 0;
  for (auto& f : files) n += f.size;
  for (auto& s : sounds) n += s.file.size;
  for (auto& m : moves) n += m.file.size + m.sound.size;
  return n;
}

std::optional<Index> read_index(std::string_view text) {
  const auto j = json::parse(text, nullptr, false);
  if (!j.is_object() || !j.contains("schema") || j["schema"] != 1 || !j.contains("themes") || !j["themes"].is_array()) return std::nullopt;
  Index x;
  x.serial = (int)number(j, "serial");
  for (auto& t : j["themes"])
    if (auto one = read(t); one && std::none_of(x.themes.begin(), x.themes.end(), [&](auto& o) { return o.id == one->id; })) x.themes.push_back(std::move(*one));
  return x;
}

Pose pose_at(const std::vector<Pose>& p, float t) {
  if (p.empty()) return {};
  const float at = std::clamp(t, 0.f, 1.f) * (float)(p.size() - 1);
  const size_t i = std::min((size_t)at, p.size() - 1), n = std::min(i + 1, p.size() - 1);
  const float k = at - (float)i;
  auto m = [&](float a, float b) { return a + (b - a) * k; };
  return {m(p[i].scale, p[n].scale), m(p[i].x, p[n].x), m(p[i].y, p[n].y), m(p[i].dx, p[n].dx), m(p[i].dy, p[n].dy)};
}

float value_at(const std::vector<float>& v, float t, float without) {
  if (v.empty()) return without;
  const float at = std::clamp(t, 0.f, 1.f) * (float)(v.size() - 1);
  const size_t i = std::min((size_t)at, v.size() - 1), n = std::min(i + 1, v.size() - 1);
  return v[i] + (v[n] - v[i]) * (at - (float)i);
}

Colours mix(const Colours& a, const Colours& b, float t) {
  t = std::clamp(t, 0.f, 1.f);
  auto one = [&](uint32_t x, uint32_t y) {
    uint32_t o = 0;
    for (int s = 0; s <= 16; s += 8) {
      const float p = (float)((x >> s) & 255), q = (float)((y >> s) & 255);
      o |= (uint32_t)std::lround(p + (q - p) * t) << s;
    }
    return o;
  };
  return {one(a.night, b.night), one(a.panel, b.panel), one(a.panel2, b.panel2), one(a.text, b.text), one(a.muted, b.muted), one(a.accent, b.accent),
          one(a.accent2, b.accent2), one(a.from, b.from), one(a.to, b.to), one(a.edge, b.edge), one(a.well, b.well), one(a.notch, b.notch)};
}

}  // namespace gl::themes
