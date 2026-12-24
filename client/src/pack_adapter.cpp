#include "pack_adapter.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <ctime>
#include "gl/log.h"
#include "gl/pack_replay.h"
#include "gl/util.h"
#include "guard.h"
#include "http.h"
#include "local_posts.h"

namespace gl {
using nlohmann::json;

packs::Places user_places() {
  packs::Places p;
  auto add = [&](const char* name, const KNOWNFOLDERID& id) {
    PWSTR w = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &w)) && w) p[name] = fs::path(w);
    CoTaskMemFree(w);
  };
  add("documents", FOLDERID_Documents);
  add("local", FOLDERID_LocalAppData);
  add("locallow", FOLDERID_LocalAppDataLow);
  add("roaming", FOLDERID_RoamingAppData);
  return p;
}

static int utc_offset_s() {
  const std::time_t t = std::time(nullptr);
  std::tm l{};
  localtime_s(&l, &t);
  return (int)(_mkgmtime(&l) - t);
}

PackAdapter::PackAdapter(packs::Pack2 pack, std::map<std::string, std::string> answers, packs::Places places, std::string token)
    : pack_(std::move(pack)), answers_(std::move(answers)), places_(std::move(places)), token_(std::move(token)) {}

void PackAdapter::start(ElapsedFn elapsed, MarkerFn on_marker, StatsFn on_stats) {
  stop();
  elapsed_ = std::move(elapsed);
  on_marker_ = std::move(on_marker);
  on_stats_ = std::move(on_stats);
  engine_ = std::make_unique<packs::Engine>(pack_, answers_, utc_offset_s());
  heard_ = false;
  told_ = nullptr;
  was_playing_ = false;
  left_ms_ = 0;
  stop_ = false;
  log_info("pack {} {}: listening", pack_.id, pack_.version);
  for (auto& [name, how] : pack_.from)
    threads_.emplace_back([this, name, how] { guarded("game pack", [&] { listen(name, how); }); });
}

void PackAdapter::stop() {
  stop_ = true;
  for (auto& t : threads_) if (t.joinable()) t.join();
  threads_.clear();
  if (!engine_) return;
  json st;
  {
    std::lock_guard lk(mu_);
    st = stats_now();
  }
  if (on_stats_ && heard_ && !st.empty() && st != told_) on_stats_(st);
  told_ = st;
}

std::string PackAdapter::match_key() const {
  std::lock_guard lk(mu_);
  return engine_ ? engine_->match_key() : std::string();
}
std::string PackAdapter::presence_key() const {
  std::lock_guard lk(mu_);
  const std::string id = engine_ && engine_->playing() ? engine_->match_id() : std::string();
  return id.empty() ? id : "pack|" + pack_.id + "|" + id;
}
bool PackAdapter::in_match() const {
  std::lock_guard lk(mu_);
  return heard_ && engine_ && engine_->playing();
}
bool PackAdapter::match_over() const {
  std::lock_guard lk(mu_);
  return was_playing_ && left_ms_ && steady_ms() - left_ms_ > 5'000;
}

// One match in one recording: then it was won or lost as a whole.
json PackAdapter::stats_now() const {
  json st = engine_->stats();
  if (pack_.split && st.contains("won")) st["result"] = st["won"] == 0 ? "Lose" : "Win";
  return st;
}

bool PackAdapter::nap(int ms) const {
  for (; ms > 0 && !stop_; ms -= 50) Sleep((DWORD)std::min(ms, 50));
  return !stop_;
}

void PackAdapter::feed(const Feed& f, int64_t late_ms) {
  std::vector<Marker> marks;
  json st;
  bool tell = false;
  {
    std::lock_guard lk(mu_);
    const int64_t rec = std::max<int64_t>(0, (elapsed_ ? elapsed_() : 0) - late_ms);
    f(*engine_, rec, unix_ms() - late_ms);
    marks = engine_->take_marks();
    if (engine_->heard() && !heard_.exchange(true)) log_info("pack {}: the game is talking to us", pack_.id);
    if (pack_.playing) {
      const bool on = engine_->playing();
      if (on) { was_playing_ = true; left_ms_ = 0; }
      else if (was_playing_ && !left_ms_) left_ms_ = steady_ms();
    }
    if (on_stats_ && heard_) {
      st = stats_now();
      if ((tell = !st.empty() && st != told_)) told_ = st;
    }
  }
  if (on_marker_) for (auto& m : marks) on_marker_(m);
  if (tell) on_stats_(st);
}

void PackAdapter::listen(const std::string& source, const json& how) {
  const auto kind = how.value("kind", "");
  WSADATA wsa;
  const bool net = kind == "tcp" || kind == "udp";
  if (net && WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
  if (kind == "http") http(source, how);
  else if (kind == "tcp") tcp(source, how);
  else if (kind == "udp") udp(source, how);
  else if (kind == "memory" || kind == "irsdk") memory(source, how, kind == "irsdk");
  else if (kind == "log") log(source, how);
  else if (kind == "http_in") posts(source, how);
  else if (kind == "replay") replay(source, how);
  if (net) WSACleanup();
}

void PackAdapter::http(const std::string& source, const json& how) {
  // http://127.0.0.1:8111/hudmsg?x: the pack reader made sure it's this PC.
  const std::string url = how.value("url", ""), start = "http://127.0.0.1:";
  const size_t slash = std::min(url.find('/', start.size()), url.size());
  HttpRequest r;
  r.host = L"127.0.0.1";
  r.port = std::atoi(url.substr(start.size(), slash - start.size()).c_str());
  r.path = slash < url.size() ? url.substr(slash) : "/";
  r.plain_http = true;
  r.timeout_ms = 1500;
  const int every = how.value("every_ms", 500);
  while (!stop_) {
    const int64_t t0 = steady_ms();
    const auto got = gl::http(r);
    const int64_t took = steady_ms() - t0;
    if (got.status == 200) {
      const auto j = json::parse(got.body, nullptr, false);
      if (!j.is_discarded()) feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.json(source, j, rec, unix); }, took / 2);
    }
    nap(got.status ? std::max(20, every - (int)took) : 2000);
  }
}

void PackAdapter::tcp(const std::string& source, const json& how) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons((u_short)how.value("port", 0));
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  while (!stop_) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return;
    if (connect(s, (sockaddr*)&to, sizeof to) == 0) {
      log_info("pack {}: connected to the game", pack_.id);
      const DWORD wait = 250;
      setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&wait, sizeof wait);
      packs::JsonStream cut;
      std::string buf(1 << 16, '\0');
      while (!stop_) {
        const int n = recv(s, buf.data(), (int)buf.size(), 0);
        if (n == 0 || (n < 0 && WSAGetLastError() != WSAETIMEDOUT)) break;
        if (n < 0) continue;
        cut.feed(std::string_view(buf.data(), (size_t)n), [&](std::string_view t) {
          const auto j = json::parse(t, nullptr, false);
          if (!j.is_discarded()) feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.json(source, j, rec, unix); });
        });
      }
    }
    closesocket(s);
    nap(2000);
  }
}

void PackAdapter::udp(const std::string& source, const json& how) {
  const int port = how.value("port", 0);
  const bool text = how.value("json", false);
  bool told = false;
  while (!stop_) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return;
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons((u_short)port);
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // this PC only, so Windows' firewall has nothing to ask
    if (bind(s, (sockaddr*)&at, sizeof at) != 0) {
      if (!std::exchange(told, true)) log_warn("pack {}: another program has port {} (error {})", pack_.id, port, WSAGetLastError());
      closesocket(s);
      nap(5000);
      continue;
    }
    const DWORD wait = 250;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&wait, sizeof wait);
    std::vector<uint8_t> buf(1 << 16);
    while (!stop_) {
      const int n = recv(s, (char*)buf.data(), (int)buf.size(), 0);
      if (n <= 0) continue;
      if (text) {
        const auto j = json::parse(std::string_view((const char*)buf.data(), (size_t)n), nullptr, false);
        if (!j.is_discarded()) feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.json(source, j, rec, unix); });
        continue;
      }
      feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.bytes(source, {buf.data(), (size_t)n}, rec, unix); });
    }
    closesocket(s);
  }
}

void PackAdapter::memory(const std::string& source, const json& how, bool irsdk) {
  const std::wstring name = irsdk ? L"Local\\IRSDKMemMapFileName" : widen(how.value("name", ""));
  const size_t want = irsdk ? 0 : (size_t)how.value("size", 0);
  const int every = how.value("every_ms", 100);
  const bool make = how.value("make", false);  // the game only fills it if somebody made it
  while (!stop_) {
    HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
    if (!h && make) h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)want, name.c_str());
    const auto* view = h ? static_cast<const uint8_t*>(MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    MEMORY_BASIC_INFORMATION mi{};
    size_t size = view && VirtualQuery(view, &mi, sizeof mi) ? mi.RegionSize : 0;
    if (want) size = std::min(size, want);
    if (size) {
      std::vector<uint8_t> now(size), last;
      do {
        std::memcpy(now.data(), view, size);
        if (now == last) continue;
        last = now;
        if (irsdk) {
          if (const auto j = packs::irsdk_json(now)) feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.json(source, *j, rec, unix); });
        } else feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.bytes(source, now, rec, unix); });
      } while (nap(every));
    }
    if (view) UnmapViewOfFile(view);
    if (h) CloseHandle(h);
    nap(2000);  // the game isn't that far yet
  }
}

void PackAdapter::log(const std::string& source, const json& how) {
  packs::LogTail tail(how["files"].get<std::vector<std::string>>(), places_);
  fs::path said;
  while (!stop_) {
    tail.poll([&](std::string_view line, bool old) { feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.line(source, line, rec, unix, old); }); });
    if (tail.file() != said && !tail.file().empty()) {
      said = tail.file();
      log_info("pack {}: reading {}", pack_.id, narrow(said.filename().wstring()));
    }
    nap(200);
  }
}

// Games that save a replay after a match: it says what happened, and when. The recording is still running
// then, or has just stopped, so the moments go back to where they belong.
void PackAdapter::replay(const std::string& source, const json& how) {
  const auto files = how["files"].get<std::vector<std::string>>();
  const std::string format = how.value("format", "");
  std::map<fs::path, fs::file_time_type> done;  // read, or from before
  for (auto& [f, t] : packs::matching_files(files, places_)) done[f] = t;
  std::map<fs::path, std::pair<fs::file_time_type, uintmax_t>> growing;
  for (bool last = false; !last;) {
    nap(3000);
    last = stop_;  // one more look: the game was closed right after the match
    for (auto& [f, t] : packs::matching_files(files, places_)) {
      if (const auto d = done.find(f); d != done.end() && d->second == t) continue;
      std::error_code ec;
      const auto size = fs::file_size(f, ec);
      if (ec || size > 200'000'000) continue;
      auto& g = growing[f];
      const bool still = g == std::pair{t, size};
      g = {t, size};
      if (!still && !last) continue;  // being written
      const auto text = read_file(f);
      const int64_t written = unix_ms() - (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(fs::file_time_type::clock::now() - t).count();
      const auto events = text ? packs::read_replay(format, *text, narrow(f.wstring()), written, utc_offset_s()) : std::nullopt;
      done[f] = t;
      log_info("pack {}: {} {}", pack_.id, narrow(f.filename().wstring()), events ? std::format("has {} events", events->size()) : "can't be read");
      if (!events) continue;
      for (auto& e : *events) {
        const int64_t late = unix_ms() - e.unix_ms, here = elapsed_ ? elapsed_() : 0;
        feed([&](packs::Engine& x, int64_t rec, int64_t unix) { x.json(source, e.what, rec, unix, late > here); }, std::max<int64_t>(0, late));
      }
    }
  }
}

void PackAdapter::posts(const std::string& source, const json& how) {
  serve_posts(how.value("port", 0), pack_.id.c_str(), stop_, elapsed_, [&](const std::string& body, int64_t received) {
    const auto j = json::parse(body, nullptr, false);
    if (!j.is_object()) return;
    // Its settings file has our token in it, so nobody else can make up moments.
    const auto auth = j.find("auth");
    if (auth == j.end() || !auth->is_object() || !auth->contains("token") || (*auth)["token"] != token_) return;
    const int64_t late = elapsed_ ? std::max<int64_t>(0, elapsed_() - received) : 0;
    feed([&](packs::Engine& e, int64_t rec, int64_t unix) { e.json(source, j, rec, unix); }, late);
  });
}

}  // namespace gl
