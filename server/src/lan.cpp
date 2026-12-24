#include "lan.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <chrono>
#include <format>
#include "gl/lan.h"
#include "gl/log.h"

namespace gl::server {
namespace {
#ifdef _WIN32
using Sock = SOCKET;
constexpr Sock kNone = INVALID_SOCKET;
void shut(Sock s) { closesocket(s); }
struct Sockets {  // counted by Windows, so one more start does no harm
  Sockets() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
  ~Sockets() { WSACleanup(); }
};
#else
using Sock = int;
constexpr Sock kNone = -1;
void shut(Sock s) { ::close(s); }
struct Sockets {};
#endif
}  // namespace

std::string LanDoor::problem() const {
  std::lock_guard lk(mu_);
  return problem_;
}

void LanDoor::start(const std::string& tag, int port) {
  if (running_.exchange(true)) return;
  if (thread_.joinable()) thread_.join();
  thread_ = std::thread([this, tag, port] { run(tag, port); });
}

void LanDoor::stop() {
  running_ = false;
  if (thread_.joinable()) thread_.join();
}

void LanDoor::run(std::string tag, int port) {
  [[maybe_unused]] Sockets sockets;
  auto say = [&](std::string p) {
    std::lock_guard lk(mu_);
    if (!p.empty() && p != problem_) log_warn("LAN Mode: {}", p);
    problem_ = std::move(p);
  };
#ifdef _WIN32
  SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // no sleeping while the party's on; ends with this thread
#endif
  Sock s = kNone;
  while (running_) {
    if (s == kNone) {
      s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
      sockaddr_in a{};
      a.sin_family = AF_INET;
      a.sin_addr.s_addr = htonl(INADDR_ANY);
      a.sin_port = htons(static_cast<unsigned short>(port));
      if (s == kNone || ::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        if (s != kNone) { shut(s); s = kNone; }
        say(std::format("Another program uses UDP port {}, so PCs can't find this server by themselves", port));
        for (int i = 0; i < 5 && running_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));  // it may only be busy for a moment
        continue;
      }
      say("");
      log_info("LAN Mode: PCs on this network can find the server (UDP port {})", port);
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{0, 300'000};
    if (::select(static_cast<int>(s) + 1, &set, nullptr, nullptr, &tv) <= 0) continue;
    char buf[256];
    sockaddr_in from{};
    socklen_t len = sizeof from;
    const auto n = ::recvfrom(s, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
    if (n <= 0) {  // Windows reports an earlier answer nobody took here
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      continue;
    }
    const auto q = read_lan_question(std::string_view(buf, static_cast<size_t>(n)));
    if (!q || q->tag != tag) continue;  // not ours: say nothing
    const std::string a = lan_answer(*q, port);
    ::sendto(s, a.data(), static_cast<int>(a.size()), 0, reinterpret_cast<sockaddr*>(&from), len);
  }
  if (s != kNone) shut(s);
  say("");
}

}  // namespace gl::server
