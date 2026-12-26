#include "gl/pack_replay.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <set>
#include "gl/unpack.h"
#include "gl/util.h"

namespace gl::packs {
using nlohmann::json;
namespace {
struct Bad {};
constexpr size_t kMost = 64'000'000;

uint32_t u32(std::string_view b, size_t at) {
  if (at + 4 > b.size()) throw Bad{};
  uint32_t v;
  std::memcpy(&v, b.data() + at, 4);
  return v;
}

std::string hash_of(const std::string& s) {
  uint64_t h = 1469598103934665603ull;  // FNV-1a: the same on every PC
  for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
  return std::format("{:016x}", h);
}

// ---------------------------------------------------------------- the archive that Blizzard's replays are in

class Archive {
 public:
  explicit Archive(std::string_view b) : b_(b) {
    if (b.substr(0, 4) == "MPQ\x1b") { user_ = b.substr(16, u32(b, 12)); base_ = u32(b, 8); }
    if (base_ + 32 > b.size() || b.substr(base_, 4) != "MPQ\x1a") throw Bad{};
    shift_ = (uint8_t)b[base_ + 14];
    hashes_ = table(u32(b, base_ + 16), u32(b, base_ + 24), "(hash table)");
    blocks_ = table(u32(b, base_ + 20), u32(b, base_ + 28), "(block table)");
  }
  std::string_view user() const { return user_; }
  std::string read(const char* name) const {
    const uint32_t a = hash(name, 1), c = hash(name, 2);
    for (size_t i = 0; i + 3 < hashes_.size(); i += 4) {
      if (hashes_[i] != a || hashes_[i + 1] != c) continue;
      const size_t k = (size_t)hashes_[i + 3] * 4;
      if (k + 3 >= blocks_.size()) throw Bad{};
      const size_t at = base_ + blocks_[k], packed = blocks_[k + 1], size = blocks_[k + 2];
      const uint32_t flags = blocks_[k + 3];
      if (at + packed > b_.size() || size > kMost || flags & 0x10000) throw Bad{};
      const std::string_view raw = b_.substr(at, packed);
      if (flags & 0x01000000) return flags & 0x200 && size > packed ? unpack(raw, size) : std::string(raw);
      // In pieces, with a list of where they start.
      if (shift_ > 15) throw Bad{};
      const size_t piece = (size_t)512 << shift_, n = (size + piece - 1) / piece;
      std::string out;
      for (size_t p = 0; p < n; ++p) {
        const size_t from = u32(raw, p * 4), to = u32(raw, p * 4 + 4), full = std::min(piece, size - out.size());
        if (from > to || to > raw.size()) throw Bad{};
        out += flags & 0x200 && to - from < full ? unpack(raw.substr(from, to - from), full) : std::string(raw.substr(from, to - from));
      }
      return out;
    }
    throw Bad{};
  }

 private:
  static const std::array<uint32_t, 0x500>& keys() {
    static const auto t = [] {
      std::array<uint32_t, 0x500> k{};
      uint32_t seed = 0x100001;
      for (uint32_t i = 0; i < 256; ++i)
        for (uint32_t j = 0, at = i; j < 5; ++j, at += 256) {
          seed = (seed * 125 + 3) % 0x2AAAAB;
          const uint32_t a = (seed & 0xFFFF) << 16;
          seed = (seed * 125 + 3) % 0x2AAAAB;
          k[at] = a | (seed & 0xFFFF);
        }
      return k;
    }();
    return t;
  }
  static uint32_t hash(std::string_view name, uint32_t kind) {
    uint32_t a = 0x7FED7FED, b = 0xEEEEEEEE;
    for (char ch : name) {
      const uint32_t c = (uint8_t)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
      a = keys()[(kind << 8) + c] ^ (a + b);
      b = c + a + b + (b << 5) + 3;
    }
    return a;
  }
  std::vector<uint32_t> table(size_t at, size_t entries, const char* name) const {
    if (entries > 65'536) throw Bad{};
    std::vector<uint32_t> v(entries * 4);
    uint32_t key = hash(name, 3), b = 0xEEEEEEEE;
    for (size_t i = 0; i < v.size(); ++i) {
      b += keys()[0x400 + (key & 255)];
      v[i] = u32(b_, base_ + at + i * 4) ^ (key + b);
      key = ((~key << 21) + 0x11111111) | (key >> 11);
      b = v[i] + b + (b << 5) + 3;
    }
    return v;
  }
  static std::string unpack(std::string_view raw, size_t size) {
    if (raw.empty()) throw Bad{};
    const std::span<const uint8_t> in{reinterpret_cast<const uint8_t*>(raw.data()) + 1, raw.size() - 1};
    auto out = raw[0] == 0x10 ? unpack_bzip2(in, size) : raw[0] == 0x02 ? inflate_zlib(in, size) : std::nullopt;
    if (!out) throw Bad{};
    return std::move(*out);
  }
  std::string_view b_, user_;
  size_t base_ = 0;
  int shift_ = 0;
  std::vector<uint32_t> hashes_, blocks_;
};

// ---------------------------------------------------------------- Blizzard's self-describing values

struct V {
  enum { None, Num, Text, List, Fields } kind = None;
  int64_t n = 0;
  std::string_view s;
  std::vector<V> list;
  std::map<int64_t, V> f;
  const V& at(int64_t k) const { static const V none; const auto it = f.find(k); return it == f.end() ? none : it->second; }
};

struct Values {
  std::string_view b;
  size_t at = 0;
  uint8_t byte() { if (at >= b.size()) throw Bad{}; return (uint8_t)b[at++]; }
  int64_t whole() {
    uint8_t c = byte();
    const bool minus = c & 1;
    uint64_t v = c >> 1 & 63;
    for (int k = 6; c & 128; k += 7) { if (k > 62) throw Bad{}; c = byte(); v |= (uint64_t)(c & 127) << k; }
    return minus ? -(int64_t)v : (int64_t)v;
  }
  std::string_view take(int64_t n) {
    if (n < 0 || (uint64_t)n > b.size() - at) throw Bad{};
    at += (size_t)n;
    return b.substr(at - (size_t)n, (size_t)n);
  }
  V read(int depth = 0) {
    if (depth > 40) throw Bad{};
    V v;
    switch (byte()) {
      case 0: { v.kind = V::List; const int64_t n = whole(); for (int64_t i = 0; i < n; ++i) v.list.push_back(read(depth + 1)); break; }
      case 1: take((whole() + 7) / 8); break;
      case 2: v.kind = V::Text; v.s = take(whole()); break;
      case 3: whole(); return read(depth + 1);
      case 4: if (byte()) return read(depth + 1); break;
      case 5: { v.kind = V::Fields; const int64_t n = whole(); for (int64_t i = 0; i < n; ++i) { const int64_t k = whole(); v.f[k] = read(depth + 1); } break; }
      case 6: v.kind = V::Num; v.n = byte(); break;
      case 7: { v.kind = V::Num; uint32_t x; std::memcpy(&x, take(4).data(), 4); v.n = x; break; }
      case 8: { v.kind = V::Num; int64_t x; std::memcpy(&x, take(8).data(), 8); v.n = x; break; }
      case 9: v.kind = V::Num; v.n = whole(); break;
      default: throw Bad{};
    }
    return v;
  }
};

// ---------------------------------------------------------------- Heroes of the Storm

std::vector<ReplayEvent> storm(std::string_view file, const std::string& path, int64_t written_ms) {
  const Archive a(file);
  Values head{a.user()};
  const V h = head.read();
  const int64_t loops = h.at(3).n;  // 16 for every second
  if (loops <= 0 || loops > 16 * 3600 * 6) throw Bad{};
  const std::string details = a.read("replay.details"), tracker = a.read("replay.tracker.events");
  Values dv{details};
  const V d = dv.read();
  struct Player { std::string name, hero, handle; int64_t team = 0, result = 0; };
  std::vector<Player> players;
  std::string all;
  for (auto& p : d.at(0).list) {
    const V& t = p.at(1);
    players.push_back({safe_utf8(p.at(0).s), safe_utf8(p.at(10).s), std::format("{}-Hero-{}-{}", t.at(0).n, t.at(2).n, t.at(4).n), p.at(5).n, p.at(8).n});
    all += players.back().handle + ";";
  }
  const std::string map = safe_utf8(d.at(1).s), id = hash_of(all + map + std::to_string(loops));
  // ...\Accounts\<number>\2-Hero-1-1234567\Replays\Multiplayer\...
  const Player* me = nullptr;
  for (auto& p : players) if (("/" + path).find(p.handle + "/") != std::string::npos || path.find(p.handle + "\\") != std::string::npos) me = &p;

  std::vector<ReplayEvent> out;
  auto add = [&](int64_t loop, json j) {
    j["id"] = id;
    j["loop"] = loop;
    j["map"] = map;
    if (me) { j["me"] = me->name; j["hero"] = me->hero; }
    out.push_back({written_ms - (loops - loop) * 1000 / 16, std::move(j)});
  };
  std::map<int64_t, const Player*> by_id;  // the numbers in the events
  auto who = [&](int64_t n) { const auto it = by_id.find(n); return it == by_id.end() ? nullptr : it->second; };
  Values t{tracker};
  int64_t loop = 0;
  bool began = false;
  while (t.at < tracker.size()) {
    loop += t.read().n;
    const int64_t kind = t.read().n;
    const V e = t.read();
    if (kind != 10) continue;  // only the game's own named events
    const std::string_view name = e.at(0).s;
    if (name == "PlayerInit") {
      std::string handle;
      int64_t n = 0;
      for (auto& x : e.at(1).list) if (x.at(0).s == "ToonHandle") handle = std::string(x.at(1).s);
      for (auto& x : e.at(2).list) if (x.at(0).s == "PlayerID") n = x.at(1).n;
      for (auto& p : players) if (p.handle == handle) by_id[n] = &p;
    } else if (name == "GatesOpen" && !began) {
      began = true;
      add(loop, {{"event", "start"}});
    } else if (name == "PlayerDeath") {
      const Player* victim = nullptr;
      bool by_me = false;
      int killers = 0;
      for (auto& x : e.at(2).list) {
        const Player* p = who(x.at(1).n);
        if (x.at(0).s == "PlayerID") victim = p;
        if (x.at(0).s == "KillingPlayer") { ++killers; by_me = by_me || (p && p == me); }
      }
      if (!victim) continue;
      json j = {{"event", "death"}, {"victim", victim->name}, {"victim_hero", victim->hero}, {"killers", killers}};
      if (me) { j["mine"] = victim == me; j["by_me"] = by_me; }
      add(loop, std::move(j));
    }
  }
  json end = {{"event", "end"}};
  if (me && (me->result == 1 || me->result == 2)) end["won"] = me->result == 1;
  add(loops, std::move(end));
  return out;
}

// ---------------------------------------------------------------- World of Tanks, World of Warships

std::vector<ReplayEvent> tanks(std::string_view file, int64_t written_ms, int utc_offset_s) {
  if (u32(file, 0) != 0x11343212) throw Bad{};
  const uint32_t n = u32(file, 4);
  if (!n || n > 8) throw Bad{};
  std::vector<json> parts;
  size_t at = 8;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t len = u32(file, at);
    if (len > file.size() - at - 4) throw Bad{};
    parts.push_back(json::parse(file.substr(at + 4, len), nullptr, false));
    at += 4 + len;
  }
  const json& a = parts[0];
  if (!a.is_object()) throw Bad{};
  auto text = [&](const char* k) { const auto it = a.find(k); return it != a.end() && it->is_string() ? safe_utf8(it->get<std::string>()) : std::string(); };
  int d = 0, mo = 0, y = 0, hh = 0, mm = 0, ss = 0;
  const std::string when = text("dateTime");
  int64_t start = 0;
  if (std::sscanf(when.c_str(), "%d.%d.%d %d:%d:%d", &d, &mo, &y, &hh, &mm, &ss) == 6)
    if (const auto t = parse_utc_iso(std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", y, mo, d, hh, mm, ss))) start = *t - utc_offset_s * 1000ll;
  if (!start || start > written_ms) throw Bad{};
  json all = {{"map", text("mapDisplayName")}, {"me", text("playerName")}, {"vehicle", text("playerVehicle")}};
  json end = {{"event", "end"}};
  int64_t ended = written_ms;
  // The result, once the battle was over for everyone: [{"common", "personal", "arenaUniqueID"}, ...]
  if (parts.size() > 1 && parts[1].is_array() && !parts[1].empty() && parts[1][0].is_object()) {
    const json& r = parts[1][0];
    if (const auto u = r.find("arenaUniqueID"); u != r.end()) all["id"] = u->is_string() ? u->get<std::string>() : u->dump();
    const json common = r.value("common", json::object()), personal = r.value("personal", json::object());
    for (auto& [k, v] : personal.items()) {
      if (!v.is_object() || !v.contains("damageDealt")) continue;
      auto num = [&](const char* f) { const auto it = v.find(f); return it != v.end() && it->is_number() ? it->get<int64_t>() : 0; };
      end["kills"] = num("kills");
      end["damage"] = num("damageDealt");
      end["survived"] = num("deathReason") == -1;
      if (common.is_object() && common.contains("winnerTeam") && common["winnerTeam"].is_number()) {
        const int64_t w = common["winnerTeam"].get<int64_t>();
        end["draw"] = w == 0;
        if (w) end["won"] = w == num("team");
      }
      break;
    }
    if (common.is_object() && common.contains("duration") && common["duration"].is_number()) ended = std::min(written_ms, start + (common["duration"].get<int64_t>() + 45) * 1000);
  }
  json begin = {{"event", "start"}};
  begin.update(all);
  end.update(all);
  return {{start, begin}, {ended, end}};
}
}  // namespace

bool knows_replay(const std::string& f) { return f == "storm" || f == "tanks"; }

std::optional<std::vector<ReplayEvent>> read_replay(const std::string& format, std::string_view file, const std::string& path, int64_t written_ms, int utc_offset_s) {
  try {
    if (format == "storm") return storm(file, path, written_ms);
    if (format == "tanks") return tanks(file, written_ms, utc_offset_s);
  } catch (const Bad&) {
  } catch (const std::exception&) {}
  return std::nullopt;
}

}  // namespace gl::packs
