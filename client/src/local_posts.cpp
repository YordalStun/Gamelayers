#include "local_posts.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include "gl/log.h"
#include "gl/util.h"

namespace gl {

void serve_posts(int port, const char* who, const std::atomic<bool>& stop, const std::function<int64_t()>& elapsed,
                 const std::function<void(const std::string&, int64_t)>& on_post) {
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { log_warn("{}: WSAStartup failed", who); return; }
  SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons((u_short)port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this PC only
  BOOL excl = TRUE;
  setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));
  if (ls == INVALID_SOCKET || bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(ls, 8) != 0) {
    log_warn("{}: couldn't listen on 127.0.0.1:{} (error {}): no events this match", who, port, WSAGetLastError());
    if (ls != INVALID_SOCKET) closesocket(ls);
    WSACleanup();
    return;
  }
  log_info("{}: listening for game state on 127.0.0.1:{}", who, port);
  while (!stop) {
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(ls, &rd);
    timeval tv{0, 200'000};
    if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
    SOCKET c = accept(ls, nullptr, nullptr);
    if (c == INVALID_SOCKET) continue;
    const int64_t received = elapsed ? elapsed() : 0;
    DWORD to = 2000;
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
    std::string req;
    char buf[8192];
    size_t body_at = std::string::npos, want = 0;
    for (;;) {
      int n = recv(c, buf, sizeof(buf), 0);
      if (n <= 0) break;
      req.append(buf, n);
      if (req.size() > (1u << 20)) break;  // a game state is a few KB
      if (body_at == std::string::npos) {
        body_at = req.find("\r\n\r\n");
        if (body_at == std::string::npos) continue;
        body_at += 4;
        const std::string head = to_lower(req.substr(0, body_at));
        if (auto p = head.find("content-length:"); p != std::string::npos)
          want = (size_t)std::strtoull(head.c_str() + p + 15, nullptr, 10);
      }
      if (req.size() - body_at >= want) break;
    }
    static const char ok[] = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send(c, ok, sizeof(ok) - 1, 0);
    closesocket(c);
    if (body_at != std::string::npos && req.rfind("POST", 0) == 0) on_post(req.substr(body_at, want), received);
  }
  closesocket(ls);
  WSACleanup();
}

}  // namespace gl
