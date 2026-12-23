#include "cs2_adapter.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <algorithm>
#include "gl/log.h"
#include "gl/packs.h"
#include "gl/util.h"
#include "guard.h"
#include "league_adapter.h"

namespace gl {

// ---- the cfg file --------------------------------------------------------

namespace {
std::wstring reg_string(HKEY root, const wchar_t* key, const wchar_t* name) {
  wchar_t buf[MAX_PATH * 2] = {};
  DWORD sz = sizeof(buf);
  if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, buf, &sz) != ERROR_SUCCESS) return {};
  return buf;
}

// Every folder that could hold CS2: the Steam folder and each of its libraries.
std::vector<fs::path> steam_libraries() {
  std::vector<fs::path> roots;
  for (auto s : {reg_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"),
                 reg_string(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath")})
    if (!s.empty()) roots.push_back(fs::path(s).make_preferred());
  std::vector<fs::path> libs;
  auto add = [&](const fs::path& p) {
    for (auto& l : libs)
      if (to_lower(l.string()) == to_lower(p.string())) return;
    libs.push_back(p);
  };
  for (auto& r : roots) {
    add(r);
    if (auto vdf = read_file(r / L"steamapps" / L"libraryfolders.vdf"))
      for (auto& l : cs2::steam_libraries(*vdf)) add(fs::path(widen(l)).make_preferred());
  }
  return libs;
}
}  // namespace

Cs2Install install_cs2_config() {
  Cs2Install out;
  for (auto& lib : steam_libraries()) {
    const fs::path cfg_dir = widen(cs2::cfg_dir_in_library(narrow(lib.wstring())));
    std::error_code ec;
    if (!fs::is_directory(cfg_dir, ec)) continue;
    out.found = true;
    const fs::path file = cfg_dir / widen(cs2::kCfgName);
    out.cfg_file = file.wstring();
    const auto old = read_file(file);
    out.token = old ? cs2::token_in_config(*old) : std::string();
    // Under the app's old name: keep its token and take it away, or CS2 would send everything twice.
    const fs::path before = cfg_dir / widen(cs2::kOldCfgName);
    if (const auto was = read_file(before)) {
      if (out.token.empty()) out.token = cs2::token_in_config(*was);
      fs::remove(before, ec);
    }
    if (out.token.empty()) out.token = random_hex(16);
    const std::string text = cs2::gsi_config(cs2::kPort, out.token);
    if (old && *old == text) return out;  // already there and up to date
    if (!atomic_write(file, text, &out.error)) {
      log_warn("cs2: couldn't write {}: {}", narrow(out.cfg_file), out.error);
      return out;
    }
    out.written = true;
    log_info("cs2: Game State Integration set up in {}", narrow(out.cfg_file));
    return out;
  }
  if (!out.found) log_info("cs2: not installed in any Steam library we can see");
  return out;
}

std::string cs2_token() {
  static std::mutex mu;
  static std::string token;
  std::lock_guard lk(mu);
  if (token.empty()) token = install_cs2_config().token;
  return token;
}

// ---- the listener --------------------------------------------------------

void Cs2Adapter::start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) {
  stop();
  elapsed_ = std::move(elapsed);
  on_marker_ = std::move(on_marker);
  on_stats_ = std::move(on_stats);
  token_ = cs2_token();
  tracker_ = cs2::Tracker{};
  on_map_ = was_on_map_ = false;
  {
    std::lock_guard lk(mu_);
    match_key_.clear();
    presence_key_.clear();
  }
  left_map_ms_ = 0;
  last_state_ms_ = 0;
  stop_ = false;
  th_ = std::thread([this] { guarded("CS2 events", [this] { run(); }); });
}

void Cs2Adapter::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
}

bool Cs2Adapter::connected() const {
  // CS2 sends a heartbeat every 10 s even when nothing happens.
  const int64_t last = last_state_ms_;
  return last && steady_ms() - last < 25'000;
}

std::string Cs2Adapter::match_key() const {
  std::lock_guard lk(mu_);
  return match_key_;
}

std::string Cs2Adapter::presence_key() const {
  std::lock_guard lk(mu_);
  return presence_key_;
}

bool Cs2Adapter::match_over() const {
  const int64_t left = left_map_ms_;
  return was_on_map_ && !on_map_ && left && steady_ms() - left > 5'000;
}

void Cs2Adapter::handle(const std::string& body, int64_t received_ms) {
  auto j = nlohmann::json::parse(body, nullptr, false);
  if (j.is_discarded()) return;
  auto out = tracker_.feed(j, token_);
  if (!tracker_.seen_state()) return;
  if (!connected()) log_info("cs2: receiving game state");
  last_state_ms_ = steady_ms();
  const bool map = tracker_.on_map();
  if (map) was_on_map_ = true;
  if (on_map_ && !map) left_map_ms_ = steady_ms();
  on_map_ = map;
  {
    std::lock_guard lk(mu_);
    presence_key_ = map ? cs2::presence_key(tracker_.map(), tracker_.mode()) : std::string();
    // The first round that goes live while we record is the moment friends'
    // recordings are lined up on. Kept for the rest of the match.
    if (out.round_went_live >= 0 && match_key_.empty() && received_ms > 0) {
      cs2::Anchor a{tracker_.map(), tracker_.mode(), out.round_went_live, unix_ms() - (elapsed_() - received_ms), received_ms};
      match_key_ = cs2::anchor_key(a);
      log_info("cs2: match key {}", match_key_);
    }
  }
  // Game state arrives ~0.1-0.3 s after it happens (CS2 buffers and throttles).
  const int64_t at = std::max<int64_t>(0, received_ms - 250);
  for (auto& m : out.markers) {
    m.time_ms = at;
    if (on_marker_) on_marker_(m);
  }
  if (out.stats_changed && on_stats_) on_stats_(tracker_.stats());
}

void Cs2Adapter::run() {
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { log_warn("cs2: WSAStartup failed"); return; }
  SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons((u_short)cs2::kPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this PC only
  BOOL excl = TRUE;
  setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));
  if (ls == INVALID_SOCKET || bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(ls, 8) != 0) {
    log_warn("cs2: couldn't listen on 127.0.0.1:{} (error {}): no CS2 events this match", cs2::kPort, WSAGetLastError());
    if (ls != INVALID_SOCKET) closesocket(ls);
    WSACleanup();
    return;
  }
  log_info("cs2: listening for game state on 127.0.0.1:{}", cs2::kPort);
  while (!stop_) {
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(ls, &rd);
    timeval tv{0, 200'000};
    if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
    SOCKET c = accept(ls, nullptr, nullptr);
    if (c == INVALID_SOCKET) continue;
    const int64_t received = elapsed_ ? elapsed_() : 0;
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
    if (body_at != std::string::npos && req.rfind("POST", 0) == 0) handle(req.substr(body_at, want), received);
  }
  closesocket(ls);
  WSACleanup();
}

// ---- packs ----------------------------------------------------------------

bool pack_records_per_match(const std::string& id) { return id == "cs2"; }

std::unique_ptr<GameAdapter> make_adapter(const std::string& id) {
  if (id == "lol") return std::make_unique<LeagueAdapter>();
  if (id == "cs2") return std::make_unique<Cs2Adapter>();
  return nullptr;
}

std::wstring prepare_packs() {
  auto r = install_cs2_config();
  if (r.written && FindWindowW(nullptr, L"Counter-Strike 2"))
    return L"Restart Counter-Strike 2 once so it starts sending kills and rounds to Lobby Tapes.";
  return {};
}

}  // namespace gl
