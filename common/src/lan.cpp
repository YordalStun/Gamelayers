#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#endif
#include "gl/lan.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <format>
#include <vector>
#include "gl/session.h"
#include "gl/util.h"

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

std::string dotted(uint32_t host_order) {
  return std::format("{}.{}.{}.{}", host_order >> 24, (host_order >> 16) & 255, (host_order >> 8) & 255, host_order & 255);
}
void add_net(std::vector<LocalNet>& out, uint32_t ip, uint32_t mask, bool broadcast) {
  if (!ip || (ip >> 24) == 127) return;
  LocalNet n{dotted(ip), broadcast && mask != 0xFFFFFFFFu ? dotted(ip | ~mask) : std::string()};
  if (std::none_of(out.begin(), out.end(), [&](auto& o) { return o.ip == n.ip; })) out.push_back(std::move(n));
}
}  // namespace

std::vector<LocalNet> local_networks() {
  std::vector<LocalNet> out;
#ifdef _WIN32
  WSADATA d;
  if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return out;
  const SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s != INVALID_SOCKET) {
    std::vector<INTERFACE_INFO> list(64);
    DWORD got = 0;
    if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, nullptr, 0, list.data(), (DWORD)(list.size() * sizeof(INTERFACE_INFO)), &got, nullptr, nullptr) == 0) {
      list.resize(got / sizeof(INTERFACE_INFO));
      for (auto& i : list) {
        if (!(i.iiFlags & IFF_UP) || (i.iiFlags & IFF_LOOPBACK) || i.iiAddress.Address.sa_family != AF_INET) continue;
        add_net(out, ntohl(i.iiAddress.AddressIn.sin_addr.s_addr), ntohl(i.iiNetmask.AddressIn.sin_addr.s_addr), (i.iiFlags & IFF_BROADCAST) != 0);
      }
    }
    closesocket(s);
  }
  WSACleanup();
#else
  ifaddrs* all = nullptr;
  if (getifaddrs(&all) != 0) return out;
  for (auto* i = all; i; i = i->ifa_next) {
    if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
    add_net(out, ntohl(reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr), ntohl(reinterpret_cast<sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr),
            (i->ifa_flags & IFF_BROADCAST) != 0);
  }
  freeifaddrs(all);
#endif
  return out;
}

bool waits_for_lan(const Session& s, int64_t now_ms) {
  auto it = s.extra.find("lan");
  if (it == s.extra.end() || !it->is_object()) return false;
  auto st = it->find("status");
  if (st == it->end() || !st->is_string() || (*st != "waiting" && *st != "uploading")) return false;
  const auto at = parse_utc_iso(s.started_utc);
  return !at || now_ms - *at < 14 * 86'400'000LL;
}

int lan_mbps(int64_t bytes, double ms) {
  if (bytes <= 0 || ms < 1) return 0;
  return static_cast<int>(std::clamp(static_cast<double>(bytes) * 8 / 1000 / ms, 1.0, 100'000.0));
}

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
