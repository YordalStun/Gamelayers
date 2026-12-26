#include "gl/release_key.h"
#include <algorithm>

namespace gl {

std::optional<std::string> read_64(const std::string& text) {
  const auto a = text.find_first_not_of(" \r\n\t"), b = text.find_last_not_of(" \r\n\t");
  if (a == std::string::npos || b - a + 1 != 88 || text.compare(b - 1, 2, "==") != 0) return std::nullopt;
  static const std::string kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  unsigned bits = 0;
  int have = 0;
  for (size_t i = a; i < b - 1; ++i) {
    const auto v = kLetters.find(text[i]);
    if (v == std::string::npos) return std::nullopt;
    bits = bits << 6 | (unsigned)v;
    if ((have += 6) >= 8) out += (char)(bits >> (have -= 8) & 255);
  }
  return out;  // 86 letters: 64 bytes
}

bool signed_by_us(const std::string& list, const std::string& signature, const std::vector<std::string>& keys, const Verify& verify) {
  const auto s = read_64(signature);
  return s && std::any_of(keys.begin(), keys.end(), [&](auto& k) {
    const auto key = read_64(k);
    return key && verify(*key, list, *s);
  });
}

}  // namespace gl
