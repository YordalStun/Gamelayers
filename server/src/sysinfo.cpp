#include "sysinfo.h"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <psapi.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace gl::server {
namespace {
// Total and idle CPU time so far, in any unit.
std::pair<uint64_t, uint64_t> cpu_times() {
#ifdef _WIN32
  FILETIME i, k, u;
  if (!GetSystemTimes(&i, &k, &u)) return {0, 0};
  auto n = [](FILETIME f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
  return {n(k) + n(u), n(i)};
#else
  std::ifstream f("/proc/stat");
  std::string cpu;
  uint64_t v = 0, total = 0, idle = 0;
  f >> cpu;
  for (int i = 0; i < 8 && (f >> v); ++i) {
    total += v;
    if (i == 3 || i == 4) idle += v;
  }
  return {total, idle};
#endif
}
}  // namespace

MachineInfo machine_info(const fs::path& dir) {
  MachineInfo m;
  m.cores = static_cast<int>(std::thread::hardware_concurrency());
  {
    static std::mutex mu;
    static std::pair<uint64_t, uint64_t> last;
    static double pct = 0;
    static int64_t at = 0;
    std::lock_guard lk(mu);
    if (!at) { last = cpu_times(); at = steady_ms(); std::this_thread::sleep_for(std::chrono::milliseconds(60)); at -= 1000; }
    if (steady_ms() - at >= 900) {
      auto now = cpu_times();
      const double total = static_cast<double>(now.first - last.first), idle = static_cast<double>(now.second - last.second);
      if (total > 0) pct = 100.0 * (1.0 - idle / total);
      last = now;
      at = steady_ms();
    }
    m.cpu_pct = pct;
  }
  std::error_code ec;
  auto sp = fs::space(dir, ec);
  if (!ec) { m.disk_total = static_cast<int64_t>(sp.capacity); m.disk_free = static_cast<int64_t>(sp.available); }
#ifdef _WIN32
  m.os = "Windows";
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof ms;
  if (GlobalMemoryStatusEx(&ms)) { m.ram_total = static_cast<int64_t>(ms.ullTotalPhys); m.ram_free = static_cast<int64_t>(ms.ullAvailPhys); }
  PROCESS_MEMORY_COUNTERS pc{};
  pc.cb = sizeof pc;
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pc, sizeof pc)) m.ram_self = static_cast<int64_t>(pc.WorkingSetSize);
#else
  utsname un{};
  m.os = uname(&un) == 0 ? un.sysname : "Linux";
  std::ifstream mi("/proc/meminfo");
  std::string key, unit;
  int64_t kb = 0;
  while (mi >> key >> kb) {
    std::getline(mi, unit);
    if (key == "MemTotal:") m.ram_total = kb * 1024;
    if (key == "MemAvailable:") { m.ram_free = kb * 1024; break; }
  }
  std::ifstream sm("/proc/self/statm");
  int64_t pages = 0, rss = 0;
  if (sm >> pages >> rss) m.ram_self = rss * sysconf(_SC_PAGESIZE);
#endif
  return m;
}

fs::path program_dir() {
#ifdef _WIN32
  wchar_t buf[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return fs::path(buf).parent_path();
#else
  std::error_code ec;
  auto p = fs::read_symlink("/proc/self/exe", ec);
  return ec ? fs::current_path() : p.parent_path();
#endif
}

std::string lan_address() {
#ifdef _WIN32
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  // Asks the system which of its addresses it would use to go out. Nothing is sent.
  std::string out = "127.0.0.1";
  auto s = socket(AF_INET, SOCK_DGRAM, 0);
#ifdef _WIN32
  if (s == INVALID_SOCKET) return out;
#else
  if (s < 0) return out;
#endif
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(53);
  inet_pton(AF_INET, "192.0.2.1", &to.sin_addr);  // a documentation address
  sockaddr_in me{};
  socklen_t len = sizeof me;
  char buf[64] = {};
  if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 &&
      inet_ntop(AF_INET, &me.sin_addr, buf, sizeof buf))
    out = buf;
#ifdef _WIN32
  closesocket(s);
#else
  close(s);
#endif
  return out;
}

}  // namespace gl::server
