#include "updater.h"
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <httplib/httplib.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include "crypto.h"
#include "gl/log.h"
#include "gl/release_key.h"
#include "gl/version.h"
#include "proc.h"

namespace gl::server {
using nlohmann::json;

namespace {
struct Source {
  std::string host = "https://github.com";
  std::vector<std::string> bases = {std::string(kUpdateRepo) + "/releases", std::string(kUpdateRepoOld) + "/releases"};
  bool test = false;
};

const Source& source() {
  static const Source s = [] {
    Source o;
    const char* e = std::getenv("LOBBYTAPES_UPDATE_URL");
    const std::string url = e ? e : "", here = "http://127.0.0.1:";
    if (url.rfind(here, 0) != 0) return o;
    const auto slash = url.find('/', here.size());
    const std::string port = url.substr(here.size(), slash == std::string::npos ? slash : slash - here.size());
    if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos) return o;
    o.host = here + port;
    o.bases = {slash == std::string::npos ? "" : url.substr(slash)};
    o.test = true;
    return o;
  }();
  return s;
}

using Sink = std::function<bool(const char*, size_t)>;

// One GET, following GitHub to where the file really is. 0 = no answer. `fresh` is called when an answer
// starts from the first byte although the rest was asked for.
int get(const std::string& path, uint64_t from, const std::function<void()>& fresh, const Sink& sink) {
  int status = 0;
  for (auto& base : source().bases) {
    httplib::Client c(source().host);
    c.set_follow_location(true);
    c.set_connection_timeout(15);
    c.set_read_timeout(30);
    httplib::Headers h = {{"User-Agent", "LobbyTapesServer"}};
    if (from) h.emplace("Range", std::format("bytes={}-", from));
    int now = 0;
    auto r = c.Get(base + path, h, [&](const httplib::Response& res) {
      now = res.status;
      if (now == 200 && from) fresh();
      return true;
    }, [&](const char* d, size_t n) { return now == 200 || now == 206 ? sink(d, n) : true; });
    if (r) now = r->status;
    else if (!now) log_info("update: no answer: {}", httplib::to_string(r.error()));
    status = now;
    if (status != 404) break;
  }
  return status;
}

// Whose signature counts. A test brings its own key; without one it stands for a release from before signing.
std::vector<std::string> keys() {
  if (!source().test) return kReleaseKeys;
  const char* k = std::getenv("LOBBYTAPES_TEST_KEY");
  return k ? std::vector<std::string>{k} : std::vector<std::string>{};
}

std::string words(int status) {
  if (!status) return "The server can't reach GitHub right now.";
  if (status == 404) return "There's no version to download right now.";
  return std::format("GitHub answered with an error ({}). It tries again later.", status);
}

std::string unpacker() {
#ifdef _WIN32
  const char* root = std::getenv("SystemRoot");  // comes with Windows 10 and 11
  return (fs::path(root ? root : "C:\\Windows") / "System32" / "tar.exe").string();
#else
  return find_program("tar").string();
#endif
}
}  // namespace

bool Updater::testing() { return source().test; }

Updater::Updater(UpdateHost host, fs::path home, fs::path data, int running)
    : host_(std::move(host)), versions_(std::move(home), std::move(data)), running_(running) {}
Updater::~Updater() { stop(); }

void Updater::start() { thread_ = std::thread([this] { run(); }); }
void Updater::stop() {
  { std::lock_guard lk(mu_); stop_ = true; }
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}
void Updater::look() {
  { std::lock_guard lk(mu_); look_ = true; }
  cv_.notify_all();
}
void Updater::install(const std::string& who) {
  { std::lock_guard lk(mu_); if (std::exchange(install_, true)) return; }
  host_.log(who, "asked for the newest version of the server");
  cv_.notify_all();
}

void Updater::say(What w, const std::string& t) {
  std::lock_guard lk(mu_);
  what_ = w;
  trouble_ = t;
  if (!t.empty()) log_warn("update: {}", t);
}

bool Updater::pause(int ms) {
  std::unique_lock lk(mu_);
  cv_.wait_for(lk, std::chrono::milliseconds(ms), [&] { return stop_ || look_ || install_; });
  return !stop_;
}

json Updater::status() {
  static constexpr const char* kWhat[] = {"idle", "looking", "getting", "ready", "restarting"};
  const auto s = versions_.load();
  std::lock_guard lk(mu_);
  return {{"build", running_}, {"state", kWhat[(int)what_]}, {"trouble", trouble_}, {"holding", what_ == What::Ready ? holding_ : ""},
          {"newest", found_.build}, {"notes", found_.notes}, {"done_bytes", done_}, {"bytes", total_},
          {"failed", s.failed}, {"looked_utc", looked_ms_ ? utc_iso(looked_ms_) : ""}};
}

void Updater::run() {
  // This version has shown that it runs once it has done so for a little while.
  if (const auto s = versions_.load(); s.trial && s.build == running_) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(testing() ? 2 : 20);
    std::unique_lock lk(mu_);
    if (cv_.wait_until(lk, until, [&] { return stop_; })) return;
    lk.unlock();
    versions_.confirm(running_);
  }
  if (const auto s = versions_.load(); !s.told) {
    host_.log("server", s.failed ? std::format("tried build {}, but it didn't run here, so build {} is back", s.failed, running_) : std::format("updated itself to build {}", running_));
    versions_.set_told();
  }

  const int64_t every = testing() ? 2'000 : 4 * 3600'000LL, quiet = testing() ? 500 : 60'000;
  int64_t next_look = steady_ms() + (testing() ? 500 : 60'000), quiet_since = 0;
  while (pause(testing() ? 200 : 5'000)) {
    bool asked, looking;
    { std::lock_guard lk(mu_); asked = install_; looking = std::exchange(look_, false); }
    try {
      if (asked || looking || steady_ms() >= next_look) {
        next_look = steady_ms() + every;
        const int had = found_.build;
        if (!find()) { std::lock_guard lk(mu_); install_ = false; continue; }
        if (found_.build != had) ready_ = false;
      }
      bool wanted = false;
      if (found_.build) {
        const auto s = versions_.load();
        if (asked) versions_.forgive(found_.build);
        wanted = asked || (host_.by_itself() && std::find(s.bad.begin(), s.bad.end(), found_.build) == s.bad.end());
      }
      if (!wanted) { std::lock_guard lk(mu_); install_ = false; continue; }
      if (!ready_ && !(ready_ = fetch())) {
        std::lock_guard lk(mu_);
        install_ = false;
        next_look = steady_ms() + std::min<int64_t>(every, 3600'000);
        found_ = {};  // look again before trying again
        continue;
      }
      if (!asked) {
        const std::string why = host_.hold();
        { std::lock_guard lk(mu_); holding_ = why; }
        if (!why.empty()) { quiet_since = 0; continue; }
        if (!quiet_since) quiet_since = steady_ms();
        if (steady_ms() - quiet_since < quiet) continue;
      }
      versions_.ready(found_.build);
      say(What::Restarting);
      log_info("update: making room for build {}", found_.build);
      host_.restart();
      return;
    } catch (const std::exception& e) {
      trouble(std::string("Something went wrong: ") + e.what());
      std::lock_guard lk(mu_);
      install_ = false;
    }
  }
}

bool Updater::find() {
  say(What::Looking);
  std::string text;
  const int status = get("/latest/download/update.json", 0, [] {}, [&](const char* d, size_t n) {
    text.append(d, n);
    return text.size() < (1u << 20);
  });
  if (status != 200) return trouble(words(status));
  if (const auto k = keys(); !k.empty()) {
    std::string sig;
    const int st = get("/latest/download/update.json" + std::string(kSignatureEnd), 0, [] {}, [&](const char* d, size_t n) {
      sig.append(d, n);
      return sig.size() < 1000;
    });
    if (st == 404) return trouble("The newest version isn't signed yet, so it's left alone. It looks again later.");
    if (st != 200) return trouble(words(st));
    if (!signed_by_us(text, sig, k, crypto::verify_p256)) return trouble("The newest version isn't signed by Lobby Tapes, so nothing was downloaded.");
  }
  std::string why;
  auto u = parse_update(text, &why);
  if (!u) { log_warn("update: {}", why); return trouble("The list of versions couldn't be read. It tries again later."); }
  std::lock_guard lk(mu_);
  looked_ms_ = unix_ms();
  trouble_.clear();
  if (u->build <= running_ || !u->server(kThisSystem)) u = UpdateInfo{};
  what_ = ready_ && u->build == found_.build ? What::Ready : What::Idle;
  found_ = std::move(*u);
  return true;
}

bool Updater::fetch() {
  std::string err;
  if (!versions_.writable(&err)) return trouble(err);
  const ServerPackage p = *found_.server(kThisSystem);
  const auto to = versions_.incoming(found_.build);
  const auto file = fs::path(to.string() + ".package");
  std::error_code ec;
  if (const auto room = fs::space(to.parent_path(), ec); !ec && room.available < p.size * 6 + (200ull << 20))
    return trouble("There isn't enough free space on the server to update. It needs " + format_bytes(p.size * 6 + (200ull << 20)) + ".");
  say(What::Getting);
  { std::lock_guard lk(mu_); done_ = 0; total_ = p.size; }

  for (int idle = 0;;) {
    uint64_t have = fs::file_size(file, ec);
    if (ec) have = 0;
    if (have >= p.size) break;
    const uint64_t before = have;
    std::ofstream out(file, std::ios::binary | (have ? std::ios::app : std::ios::trunc));
    bool stopping = false;
    const int status = get("/download/" + p.tag + "/" + p.name, have, [&] {
      out.close();
      out.open(file, std::ios::binary | std::ios::trunc);
      have = 0;
    }, [&](const char* d, size_t n) {
      if (have + n > p.size || !out.write(d, static_cast<std::streamsize>(n))) return false;
      have += n;
      std::lock_guard lk(mu_);
      done_ = have;
      return !(stopping = stop_);
    });
    out.close();
    if (stopping) return false;
    if (!out) { fs::remove(file, ec); return trouble("The new version couldn't be saved on the server."); }
    if (have >= p.size) break;
    idle = have > before ? 0 : idle + 1;
    if (idle >= 4 || (status >= 400 && status < 500 && status != 408 && status != 429)) { fs::remove(file, ec); return trouble(words(status)); }
    std::unique_lock lk(mu_);
    if (cv_.wait_for(lk, std::chrono::seconds(1 << idle), [&] { return stop_; })) return false;
  }
  if (crypto::sha256_file(file) != p.sha256) {
    fs::remove(file, ec);
    return trouble("What was downloaded isn't what it should be, so it was thrown away.");
  }

  fs::remove_all(to, ec);
  fs::create_directories(to, ec);
  const auto tar = unpacker();
  if (tar.empty()) return trouble("The server needs the program \"tar\" to unpack a new version.");
  const auto r = run_program({tar, "-xf", file.string(), "-C", to.string(), "--strip-components=1"}, 300'000);
  fs::remove(file, ec);
  const auto exe = to / kServerFile;
  if (r.code != 0 || !fs::is_regular_file(exe, ec)) {
    log_warn("update: tar: {} {}", r.code, r.err);
    fs::remove_all(to, ec);
    return trouble("The new version couldn't be unpacked.");
  }
#ifndef _WIN32
  fs::permissions(exe, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec, ec);
#endif
  // Does it start here at all, and is it what the list says? Better to know before stopping this one.
  const auto v = run_program({exe.string(), "--worker", std::to_string(found_.build), "--version"}, 60'000);
  if (v.code != 0 || (!testing() && v.out.find(std::format(" build {} ", found_.build)) == std::string::npos)) {
    log_warn("update: build {} says {} \"{}\" {}", found_.build, v.code, trim(v.out), v.err);
    fs::remove_all(to, ec);
    return trouble(std::format("Build {} doesn't run on this server, so it stays on build {}.", found_.build, running_));
  }
  log_info("update: build {} is here", found_.build);
  say(What::Ready);
  return true;
}

}  // namespace gl::server
