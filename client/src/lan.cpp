#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include "lan.h"
#include <algorithm>
#include <mutex>
#include "gl/lan.h"
#include "gl/log.h"
#include "gl/util.h"

namespace gl {
namespace {
std::mutex g_mu;
std::optional<LanRoute> g_route;

sockaddr_in address(const char* ip, int port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((u_short)port);
  inet_pton(AF_INET, ip, &a.sin_addr);
  return a;
}
}  // namespace

std::optional<LanRoute> lan_route() {
  std::lock_guard lk(g_mu);
  return g_route;
}

void set_lan_route(std::optional<LanRoute> r) {
  std::lock_guard lk(g_mu);
  if (r == g_route) return;
  if (r) log_info("LAN Mode: the server is on this network, at {}:{}", r->host, r->port);
  else log_info("LAN Mode: back to the server's usual address");
  g_route = std::move(r);
}

std::string lan_over(const std::string& host) {
  WSADATA d;
  if (host.empty() || WSAStartup(MAKEWORD(2, 2), &d) != 0) return "";
  // It may be a name ("my-server"): the number behind it.
  auto a = address("0.0.0.0", 0);
  addrinfo want{}, *got = nullptr;
  want.ai_family = AF_INET;
  if (getaddrinfo(host.c_str(), nullptr, &want, &got) == 0 && got) a = *(const sockaddr_in*)got->ai_addr;
  if (got) freeaddrinfo(got);
  char ip[INET_ADDRSTRLEN] = "";
  inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip);
  bool same = std::string(ip).rfind("127.", 0) == 0;
  for (auto& n : local_networks()) same |= n.ip == ip;
  DWORD index = 0;
  MIB_IF_ROW2 row{};
  std::string over = same ? "same" : "";
  if (!same && a.sin_addr.s_addr != 0 && GetBestInterfaceEx((sockaddr*)&a, &index) == NO_ERROR) {
    row.InterfaceIndex = index;
    if (GetIfEntry2(&row) == NO_ERROR) over = row.Type == IF_TYPE_IEEE80211 ? "wifi" : row.Type == IF_TYPE_ETHERNET_CSMACD ? "cable" : "";
  }
  WSACleanup();
  return over;
}

std::vector<LanRoute> ask_lan(const std::string& tag, const std::vector<int>& ports, int wait_ms) {
  std::vector<LanRoute> found;
  WSADATA d;
  if (tag.empty() || WSAStartup(MAKEWORD(2, 2), &d) != 0) return found;
  const LanQuestion q{tag, random_hex(6)};
  const std::string text = lan_question(q.tag, q.nonce);
  // One socket per network, or Windows would only ask on the one it likes best. The first is for a server on this very PC.
  struct Ear { SOCKET s; std::vector<std::string> to; };
  std::vector<Ear> ears;
  auto open = [&](const std::string& ip, std::vector<std::string> to) {
    const SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return;
    const BOOL yes = TRUE;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof yes);
    const auto a = address(ip.c_str(), 0);
    if (::bind(s, (const sockaddr*)&a, sizeof a) != 0) { closesocket(s); return; }
    ears.push_back({s, std::move(to)});
  };
  open("127.0.0.1", {"127.0.0.1"});
  for (auto& n : local_networks()) {
    std::vector<std::string> to{"255.255.255.255"};
    if (!n.broadcast.empty()) to.push_back(n.broadcast);
    open(n.ip, std::move(to));
    if (ears.size() >= 32) break;
  }
  const ULONGLONG t0 = GetTickCount64();
  for (int round = 0; found.empty(); ++round) {
    const ULONGLONG now = GetTickCount64() - t0;
    if (now >= (ULONGLONG)wait_ms) break;
    // Asked three times: such messages can get lost, above all over Wi-Fi.
    if (round < 3)
      for (auto& e : ears)
        for (auto& to : e.to)
          for (size_t i = 0; i < ports.size(); ++i) {
            if (std::find(ports.begin(), ports.begin() + i, ports[i]) != ports.begin() + i) continue;
            const auto a = address(to.c_str(), ports[i]);
            ::sendto(e.s, text.data(), (int)text.size(), 0, (const sockaddr*)&a, sizeof a);
          }
    const ULONGLONG until = round < 2 ? std::min<ULONGLONG>((ULONGLONG)wait_ms, now + 250) : (ULONGLONG)wait_ms;
    while (found.empty()) {
      const ULONGLONG at = GetTickCount64() - t0;
      if (at >= until) break;
      fd_set set;
      FD_ZERO(&set);
      for (auto& e : ears) FD_SET(e.s, &set);
      timeval tv{0, (long)std::min<ULONGLONG>(until - at, 200) * 1000};
      if (::select(0, &set, nullptr, nullptr, &tv) <= 0) { if (ears.empty()) Sleep(20); continue; }
      for (auto& e : ears) {
        if (!FD_ISSET(e.s, &set)) continue;
        char buf[256];
        sockaddr_in from{};
        int len = sizeof from;
        const int n = ::recvfrom(e.s, buf, sizeof buf, 0, (sockaddr*)&from, &len);
        if (n <= 0) continue;  // "nobody listens there" from a PC without a server comes back this way
        const auto port = read_lan_answer(std::string_view(buf, (size_t)n), q);
        char ip[INET_ADDRSTRLEN] = "";
        if (!port || !inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip)) continue;
        const LanRoute r{ip, *port};
        if (std::find(found.begin(), found.end(), r) == found.end()) found.push_back(r);
      }
    }
  }
  for (auto& e : ears) closesocket(e.s);
  WSACleanup();
  return found;
}

}  // namespace gl
