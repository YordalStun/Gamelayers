#include "gl/unpack.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <vector>

namespace gl {
namespace {
struct End {};  // the data stops, or makes no sense

// ---------------------------------------------------------------- zlib: bits from the low end

struct Low {
  std::span<const uint8_t> in;
  size_t at = 0;
  uint32_t have = 0;
  int n = 0;
  int bit() {
    if (!n) { if (at >= in.size()) throw End{}; have = in[at++]; n = 8; }
    const int b = have & 1;
    have >>= 1, --n;
    return b;
  }
  int bits(int k) { int v = 0; for (int i = 0; i < k; ++i) v |= bit() << i; return v; }
};

struct Huff {
  std::array<int, 16> count{};
  std::vector<int> sym;
  explicit Huff(const std::vector<int>& len) {
    for (int l : len) ++count[(size_t)l];
    count[0] = 0;
    std::array<int, 16> at{};
    for (size_t i = 1; i < 16; ++i) at[i] = at[i - 1] + count[i - 1];
    sym.resize(len.size());
    for (size_t s = 0; s < len.size(); ++s) if (len[s]) sym[(size_t)at[(size_t)len[s]]++] = (int)s;
  }
  int next(Low& b) const {
    int code = 0, first = 0, index = 0;
    for (size_t l = 1; l < 16; ++l) {
      code |= b.bit();
      if (code - first < count[l]) return sym[(size_t)(index + code - first)];
      index += count[l];
      first = (first + count[l]) << 1;
      code <<= 1;
    }
    throw End{};
  }
};

std::string inflate(Low b, size_t most) {
  static constexpr int kLen[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static constexpr int kLenBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static constexpr int kDist[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  std::string out;
  for (bool last = false; !last;) {
    last = b.bit();
    const int kind = b.bits(2);
    if (kind == 0) {
      b.n = 0;
      if (b.at + 4 > b.in.size()) throw End{};
      const size_t len = b.in[b.at] | (size_t)b.in[b.at + 1] << 8;
      b.at += 4;
      if (b.at + len > b.in.size() || out.size() + len > most) throw End{};
      out.append(reinterpret_cast<const char*>(b.in.data()) + b.at, len);
      b.at += len;
      continue;
    }
    std::vector<int> ll, dl;
    if (kind == 1) {
      ll.assign(144, 8); ll.insert(ll.end(), 112, 9); ll.insert(ll.end(), 24, 7); ll.insert(ll.end(), 8, 8);
      dl.assign(30, 5);
    } else if (kind == 2) {
      static constexpr int kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      const int nl = b.bits(5) + 257, nd = b.bits(5) + 1, nc = b.bits(4) + 4;
      std::vector<int> cl(19);
      for (int i = 0; i < nc; ++i) cl[(size_t)kOrder[i]] = b.bits(3);
      const Huff ch(cl);
      std::vector<int> all;
      while ((int)all.size() < nl + nd) {
        const int s = ch.next(b);
        if (s < 16) { all.push_back(s); continue; }
        if (s == 16 && all.empty()) throw End{};
        const int v = s == 16 ? all.back() : 0, k = s == 16 ? 3 + b.bits(2) : s == 17 ? 3 + b.bits(3) : 11 + b.bits(7);
        all.insert(all.end(), (size_t)k, v);
      }
      if ((int)all.size() != nl + nd) throw End{};
      ll.assign(all.begin(), all.begin() + nl);
      dl.assign(all.begin() + nl, all.end());
    } else throw End{};
    const Huff lh(ll), dh(dl);
    for (;;) {
      const int s = lh.next(b);
      if (s == 256) break;
      if (s < 256) { out += (char)s; }
      else {
        if (s > 285) throw End{};
        const size_t len = (size_t)(kLen[s - 257] + b.bits(kLenBits[s - 257]));
        const int d = dh.next(b);
        if (d > 29) throw End{};
        const size_t dist = (size_t)(kDist[d] + b.bits(d < 4 ? 0 : d / 2 - 1));
        if (dist > out.size()) throw End{};
        for (size_t i = 0; i < len; ++i) out += out[out.size() - dist];
      }
      if (out.size() > most) throw End{};
    }
  }
  return out;
}

// ---------------------------------------------------------------- bzip2: bits from the high end

struct High {
  std::span<const uint8_t> in;
  size_t at = 0;
  uint32_t have = 0;
  int n = 0;
  int bit() {
    if (!n) { if (at >= in.size()) throw End{}; have = in[at++]; n = 8; }
    return have >> --n & 1;
  }
  uint32_t bits(int k) { uint32_t v = 0; while (k--) v = v << 1 | (uint32_t)bit(); return v; }
};

std::string bunzip(High b, size_t most) {
  if (b.bits(8) != 'B' || b.bits(8) != 'Z' || b.bits(8) != 'h') throw End{};
  const size_t block = (b.bits(8) - '0') * 100'000;
  if (block < 100'000 || block > 900'000) throw End{};
  std::string out;
  for (;;) {
    const uint64_t magic = (uint64_t)b.bits(24) << 24 | b.bits(24);
    if (magic == 0x177245385090) return out;
    if (magic != 0x314159265359) throw End{};
    b.bits(32);  // a checksum
    if (b.bit()) throw End{};  // "randomised": nothing has made those for 25 years
    const size_t origin = b.bits(24);
    std::vector<uint8_t> front;
    const uint32_t used = b.bits(16);
    for (int i = 0; i < 16; ++i)
      if (used >> (15 - i) & 1) { const uint32_t w = b.bits(16); for (int j = 0; j < 16; ++j) if (w >> (15 - j) & 1) front.push_back((uint8_t)(i * 16 + j)); }
    const int groups = (int)b.bits(3), picks = (int)b.bits(15), eob = (int)front.size() + 1;
    if (front.empty() || groups < 2 || groups > 6 || picks < 1) throw End{};
    std::vector<int> order((size_t)groups), sel((size_t)picks);
    std::iota(order.begin(), order.end(), 0);
    for (auto& s : sel) {
      int k = 0;
      while (b.bit()) if (++k >= groups) throw End{};
      std::rotate(order.begin(), order.begin() + k, order.begin() + k + 1);
      s = order[0];
    }
    struct Table { std::array<int, 22> count{}, first{}, index{}; std::vector<int> sym; };
    std::vector<Table> tables((size_t)groups);
    for (auto& t : tables) {
      std::vector<int> len((size_t)eob + 1);
      int l = (int)b.bits(5);
      for (auto& x : len) {
        for (;;) { if (l < 1 || l > 20) throw End{}; if (!b.bit()) break; l += b.bit() ? -1 : 1; }
        x = l;
      }
      for (int x : len) ++t.count[(size_t)x];
      int code = 0, index = 0;
      for (size_t i = 1; i <= 20; ++i) { t.first[i] = code; t.index[i] = index; code = (code + t.count[i]) << 1; index += t.count[i]; }
      for (int i = 1; i <= 20; ++i) for (size_t s = 0; s < len.size(); ++s) if (len[s] == i) t.sym.push_back((int)s);
    }
    std::vector<uint32_t> tt;
    size_t group = 0;
    int left = 0;
    const Table* t = nullptr;
    auto next = [&] {
      if (!left) { if (group >= sel.size()) throw End{}; t = &tables[(size_t)sel[group++]]; left = 50; }
      --left;
      int code = 0;
      for (size_t l = 1; l <= 20; ++l) {
        code = code << 1 | b.bit();
        if (const int d = code - t->first[l]; d >= 0 && d < t->count[l]) return t->sym[(size_t)(t->index[l] + d)];
      }
      throw End{};
    };
    size_t run = 0, step = 1;
    for (;;) {
      const int s = next();
      if (s <= 1) { run += step << s; step <<= 1; if (run > block) throw End{}; continue; }  // how many of the front one
      if (run) { if (tt.size() + run > block) throw End{}; tt.insert(tt.end(), run, front[0]); run = 0; }
      step = 1;
      if (s == eob) break;
      if (tt.size() >= block) throw End{};
      std::rotate(front.begin(), front.begin() + (s - 1), front.begin() + s);
      tt.push_back(front[0]);
    }
    if (origin >= tt.size()) throw End{};
    std::array<uint32_t, 257> c{};
    for (uint32_t x : tt) ++c[(x & 255) + 1];
    for (size_t i = 1; i < 257; ++i) c[i] += c[i - 1];
    for (uint32_t i = 0; i < tt.size(); ++i) tt[c[tt[i] & 255]++] |= i << 8;
    uint32_t p = tt[origin] >> 8;
    int same = 0, before = -1;
    for (size_t i = 0; i < tt.size(); ++i) {
      const uint32_t x = tt[p];
      p = x >> 8;
      const int ch = (int)(x & 255);
      if (same == 4) { if (out.size() + (size_t)ch > most) throw End{}; out.append((size_t)ch, (char)before); same = 0; before = -1; continue; }
      same = ch == before ? same + 1 : 1;
      before = ch;
      out += (char)ch;
    }
    if (out.size() > most) throw End{};
  }
}
}  // namespace

std::optional<std::string> inflate_zlib(std::span<const uint8_t> in, size_t most) {
  if (in.size() < 6 || (in[0] & 15) != 8 || (in[0] * 256 + in[1]) % 31 || in[1] & 32) return std::nullopt;
  try { return inflate({in.subspan(2)}, most); } catch (const End&) { return std::nullopt; }
}
std::optional<std::string> unpack_bzip2(std::span<const uint8_t> in, size_t most) {
  try { return bunzip({in}, most); } catch (const End&) { return std::nullopt; }
}

}  // namespace gl
