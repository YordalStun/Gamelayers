#include "gl/lan.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <vector>

namespace gl {
namespace {
constexpr std::string_view kAsk = "LobbyTapes?", kHere = "LobbyTapes!";
constexpr size_t kLongest = 128;

bool plain(std::string_view s) {
  return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) != 0; });
}
std::vector<std::string_view> words(std::string_view s) {
  std::vector<std::string_view> out;
  while (!s.empty() && out.size() < 6) {
    const size_t n = s.find(' ');
    out.push_back(s.substr(0, n));
    s = n == std::string_view::npos ? std::string_view{} : s.substr(n + 1);
  }
  return out;
}
}  // namespace

std::string lan_question(const std::string& tag, const std::string& nonce) { return std::format("{} 1 {} {}", kAsk, tag, nonce); }

std::optional<LanQuestion> read_lan_question(std::string_view p) {
  if (p.size() > kLongest) return std::nullopt;
  const auto w = words(p);
  if (w.size() != 4 || w[0] != kAsk || w[1] != "1" || !plain(w[2]) || !plain(w[3])) return std::nullopt;
  return LanQuestion{std::string(w[2]), std::string(w[3])};
}

std::string lan_answer(const LanQuestion& q, int port) { return std::format("{} 1 {} {} {}", kHere, q.tag, q.nonce, port); }

std::optional<int> read_lan_answer(std::string_view p, const LanQuestion& q) {
  if (p.size() > kLongest) return std::nullopt;
  const auto w = words(p);
  if (w.size() != 5 || w[0] != kHere || w[1] != "1" || w[2] != q.tag || w[3] != q.nonce) return std::nullopt;
  if (w[4].empty() || w[4].size() > 5 || !std::all_of(w[4].begin(), w[4].end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return std::nullopt;
  const int port = std::atoi(std::string(w[4]).c_str());
  return port > 0 && port < 65536 ? std::optional<int>(port) : std::nullopt;
}

std::string plain_ip(std::string_view ip) {
  constexpr std::string_view mapped = "::ffff:";
  if (ip.size() > mapped.size() && ip.find('.') != std::string_view::npos &&
      std::equal(mapped.begin(), mapped.end(), ip.begin(), [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); }))
    ip.remove_prefix(mapped.size());
  return std::string(ip);
}

}  // namespace gl
