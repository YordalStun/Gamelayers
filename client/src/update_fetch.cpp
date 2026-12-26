#include "update_fetch.h"
#include <atomic>
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <format>
#include <utility>
#include <nlohmann/json.hpp>
#include "gl/log.h"
#include "gl/release_key.h"
#include "gl/version.h"
#include "http.h"

namespace gl::update {
namespace {

struct Source {
  std::wstring host = L"github.com";
  int port = 443;
  std::string base = std::string(kRepo) + "/releases";
  bool plain = false;
};

std::wstring env(const wchar_t* name) {
  wchar_t b[512];
  const DWORD n = GetEnvironmentVariableW(name, b, (DWORD)std::size(b));
  return n && n < std::size(b) ? std::wstring(b, n) : std::wstring();
}

const Source& source() {
  static const Source s = [] {
    Source o;
    const std::string url = narrow(env(L"LOBBYTAPES_UPDATE_URL"));
    const std::string here = "http://127.0.0.1:";
    if (url.rfind(here, 0) != 0) return o;
    const auto slash = url.find('/', here.size());
    const int port = std::atoi(url.substr(here.size(), slash == std::string::npos ? slash : slash - here.size()).c_str());
    if (port <= 0 || port > 65535) return o;
    return Source{L"127.0.0.1", port, slash == std::string::npos ? "" : url.substr(slash), true};
  }();
  return s;
}

HttpRequest request(const std::string& path) {
  HttpRequest r;
  r.host = source().host;
  r.port = source().port;
  r.plain_http = source().plain;
  r.path = source().base + path;
  r.timeout_ms = 20'000;
  return r;
}

std::string trouble(const HttpResult& r) {
  if (r.status == 0) return "GitHub can't be reached. This PC may be offline.";
  if (r.status == 404) return "There's no version to download right now.";
  return std::format("GitHub answered with an error ({}). Try again in a few minutes.", r.status);
}

// Empty if it can't be read, or if go_on said to stop: a video can be big, and nobody waits for one.
std::string sha256_file(const fs::path& p, const std::function<bool()>& go_on) {
  FILE* f = _wfopen(p.c_str(), L"rb");
  if (!f) return {};
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  std::string out;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 && BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
    std::string buf(1 << 20, '\0');
    bool ok = true;
    for (size_t n; ok && (n = std::fread(buf.data(), 1, buf.size(), f)) > 0;)
      ok = BCryptHashData(h, (PUCHAR)buf.data(), (ULONG)n, 0) == 0 && (!go_on || go_on());
    UCHAR d[32];
    if (ok && !std::ferror(f) && BCryptFinishHash(h, d, sizeof d, 0) == 0)
      for (UCHAR b : d) out += std::format("{:02x}", b);
  }
  if (h) BCryptDestroyHash(h);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  std::fclose(f);
  return out;
}

bool verify_p256(const std::string& key, const std::string& text, const std::string& sig) {
  if (key.size() != 64 || sig.size() != 64) return false;
  const BCRYPT_ECCKEY_BLOB head{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
  std::string blob((const char*)&head, sizeof head);
  blob += key;
  BCRYPT_ALG_HANDLE hash = nullptr, alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  BCRYPT_KEY_HANDLE k = nullptr;
  UCHAR d[32];
  const bool ok = BCryptOpenAlgorithmProvider(&hash, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 && BCryptCreateHash(hash, &h, nullptr, 0, nullptr, 0, 0) == 0 &&
                  BCryptHashData(h, (PUCHAR)text.data(), (ULONG)text.size(), 0) == 0 && BCryptFinishHash(h, d, sizeof d, 0) == 0 &&
                  BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) == 0 &&
                  BCryptImportKeyPair(alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &k, (PUCHAR)blob.data(), (ULONG)blob.size(), 0) == 0 &&
                  BCryptVerifySignature(k, nullptr, d, sizeof d, (PUCHAR)sig.data(), (ULONG)sig.size(), 0) == 0;
  if (k) BCryptDestroyKey(k);
  if (h) BCryptDestroyHash(h);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  if (hash) BCryptCloseAlgorithmProvider(hash, 0);
  return ok;
}

// Whose signature counts. A test brings its own key; without one it stands for a release from before signing.
std::vector<std::string> keys() {
  if (!source().plain) return kReleaseKeys;
  const auto k = narrow(env(L"LOBBYTAPES_TEST_KEY"));
  return k.empty() ? std::vector<std::string>{} : std::vector<std::string>{k};
}

uint64_t size_of(const fs::path& p) {
  std::error_code ec;
  const auto n = fs::file_size(p, ec);
  return ec ? 0 : (uint64_t)n;
}

fs::path stage(int build) { return folder() / std::to_wstring(build); }

int folder_build(const fs::path& p) {
  const auto n = p.filename().wstring();
  if (n.empty() || n.size() > 9 || !std::all_of(n.begin(), n.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) return 0;
  return std::stoi(n);
}

// A half-downloaded file. A video's has its fingerprint for a name, so it carries on when a newer
// version comes out in between.
fs::path part_of(const UpdateInfo& u, const UpdateFile& f) {
  return f.kind == UpdateFile::Media ? folder() / widen(f.sha256.substr(0, 32) + ".part") : fs::path(file_of(u, f).wstring() + L".part");
}

// Videos that have been checked, by fingerprint: their size and time. A small update doesn't have to
// read gigabytes of videos that are still the same.
fs::path checked_file() { return folder() / L"checked.json"; }

nlohmann::json checked() {
  auto j = nlohmann::json::parse(read_file(checked_file()).value_or(""), nullptr, false);
  return j.is_object() ? j : nlohmann::json::object();
}

nlohmann::json looks(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return {size_of(p), ec ? int64_t{0} : (int64_t)t.time_since_epoch().count()};
}

// Is this the video? Read from start to end the first time, after that a look is enough.
bool same_video(const fs::path& p, const UpdateFile& f, const std::function<bool()>& go_on) {
  if (size_of(p) != f.size) return false;
  auto known = checked();
  const auto now = looks(p);
  if (auto it = known.find(f.sha256); it != known.end() && *it == now) return true;
  if (sha256_file(p, go_on) != f.sha256) return false;
  known[f.sha256] = now;
  atomic_write(checked_file(), known.dump());
  return true;
}

// The same video, downloaded for another version that isn't installed yet: one file in two places,
// so it takes no room and that version stays complete.
bool from_another(const UpdateInfo& u, const UpdateFile& f, const std::function<bool()>& go_on) {
  std::error_code ec;
  std::vector<fs::path> there;
  for (auto& e : fs::directory_iterator(folder(), ec))
    if (const int b = folder_build(e.path()); b > 0 && b != u.build) there.push_back(e.path() / widen(f.name));
  for (auto& p : there) {
    if (!same_video(p, f, go_on)) continue;
    fs::remove(file_of(u, f), ec);
    fs::create_hard_link(p, file_of(u, f), ec);
    if (ec) fs::rename(p, file_of(u, f), ec);
    if (!ec) return true;
  }
  return false;
}

constexpr uint64_t kInstallRoom = 150ull << 20;

// What has to stay free besides the download. A big one leaves the PC some room to breathe.
uint64_t spare(uint64_t need) { return need > (500ull << 20) ? 1ull << 30 : kInstallRoom; }

bool nearly_full(const fs::path& dir) {
  std::error_code ec;
  const auto room = fs::space(dir, ec);
  return !ec && room.available < kInstallRoom / 2;
}

// One file into `to`, carrying on where an earlier try stopped.
Got fetch_file(const UpdateFile& f, const fs::path& part, const fs::path& to, const std::function<bool(uint64_t)>& go_on, bool* full, std::string* why) {
  std::error_code ec;
  int idle = 0;      // tries in a row that brought nothing
  bool redone = false;
  for (;;) {
    uint64_t have = size_of(part);
    if (have > f.size) { fs::remove(part, ec); have = 0; }
    if (have == f.size) {
      const auto go = [&] { return go_on(have); };
      const bool right = f.kind == UpdateFile::Media ? same_video(part, f, go) : sha256_file(part, go) == f.sha256;
      if (!right && !go()) return Got::Stopped;
      if (right) {
        fs::rename(part, to, ec);
        if (!ec) return Got::All;
        *why = "The download couldn't be saved.";
        return Got::Failed;
      }
      log_warn("update: {} doesn't match its fingerprint", f.name);
      fs::remove(part, ec);
      if (std::exchange(redone, true)) {
        *why = "What was downloaded isn't what it should be, so it was thrown away.";
        return Got::Failed;
      }
      continue;
    }
    FILE* out = _wfopen(part.c_str(), have ? L"ab" : L"wb");
    if (!out) { *why = "The download couldn't be saved."; return Got::Failed; }
    const uint64_t before = have;
    bool stopped = false, broken = false;
    uint64_t looked = have;
    auto r = request("/download/" + f.tag + "/" + f.name);
    if (have) r.range = std::format("bytes={}-", have);
    r.on_status = [&](int status) {
      if (status != 200 || !have) return;  // 200 to a request for the rest: it sends everything again
      std::fclose(out);
      out = _wfopen(part.c_str(), L"wb");
      have = looked = 0;
    };
    r.sink = [&](const char* d, size_t n) {
      if (!out || have + n > f.size || std::fwrite(d, 1, n, out) != n) { broken = true; return false; }
      have += n;
      if (have - std::min(have, looked) >= (32u << 20)) {  // something else may be filling the drive
        looked = have;
        if (nearly_full(part.parent_path())) { broken = *full = true; return false; }
      }
      stopped = !go_on(have);
      return !stopped;
    };
    const auto res = from_github(r);
    if (out && std::fclose(out) != 0) broken = true;
    if (stopped) return Got::Stopped;
    if (broken) {
      *full = *full || nearly_full(part.parent_path());
      fs::remove(part, ec);
      *why = *full ? "This drive is full, so the download was stopped and taken away again." : "The download couldn't be saved.";
      return Got::Failed;
    }
    if (have == f.size) continue;
    idle = have > before ? 0 : idle + 1;
    if (idle >= 4 || (res.status >= 400 && res.status < 500 && res.status != 408 && res.status != 416 && res.status != 429)) {
      *why = trouble(res);
      return Got::Failed;
    }
    if (res.status == 416) fs::remove(part, ec);
    log_info("update: {} stopped at {} of {} ({}), carrying on", f.name, have, f.size, res.status ? std::to_string(res.status) : res.error);
    for (int i = 0; i < 10 * (1 << idle); ++i) {
      if (!go_on(have)) return Got::Stopped;
      Sleep(100);
    }
  }
}

}  // namespace

HttpResult from_github(HttpRequest r) {
  static std::atomic<bool> old_name{false};
  const std::string path = r.path;
  if (path.rfind(kRepo, 0) != 0) return http(r);  // a test's own server
  auto ask = [&](bool old) {
    r.path = old ? kOldRepo + path.substr(std::string_view(kRepo).size()) : path;
    return http(r);
  };
  const bool first = old_name;
  auto got = ask(first);
  if (got.status != 404) return got;
  auto other = ask(!first);
  if (other.status < 200 || other.status >= 300) return got;
  old_name = !first;
  return other;
}

bool testing() { return source().plain; }
int test_port() { return source().plain ? source().port : 0; }

int my_build() {
  static const int b = [] {
    const int pretend = testing() ? std::atoi(narrow(env(L"LOBBYTAPES_TEST_BUILD")).c_str()) : 0;
    return pretend > 0 ? pretend : this_build().build;
  }();
  return b;
}

static fs::path in_app_data(const wchar_t* name) {
  PWSTR p = nullptr;
  fs::path base;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) base = p;
  CoTaskMemFree(p);
  if (base.empty()) base = fs::temp_directory_path();
  std::error_code ec;
  const auto dir = base / L"LobbyTapes" / name;
  fs::create_directories(dir, ec);
  return dir;
}
fs::path folder() { return in_app_data(L"updates"); }
fs::path media_folder() { return in_app_data(L"media"); }

std::optional<UpdateInfo> newest(std::string* why) {
  const auto r = from_github(request("/latest/download/update.json"));
  if (r.status != 200) {
    *why = trouble(r);
    log_info("update: no list, {}", r.status ? std::to_string(r.status) : r.error);
    return std::nullopt;
  }
  if (const auto k = keys(); !k.empty()) {
    const auto s = from_github(request("/latest/download/update.json" + std::string(kSignatureEnd)));
    const bool good = s.status == 200 && signed_by_us(r.body, s.body, k, verify_p256);
    if (!good) {
      *why = s.status == 200   ? "The newest version isn't signed by Lobby Tapes, so nothing was downloaded."
             : s.status == 404 ? "The newest version isn't signed yet. Try again in a while."
                               : trouble(s);
      log_warn("update: no good signature ({}), left alone", s.status);
      return std::nullopt;
    }
  }
  std::string odd;
  auto u = parse_update(r.body, &odd);
  if (!u) {
    log_warn("update: {}", odd);
    *why = "The list of versions couldn't be read. Try again later.";
  }
  return u;
}

bool matches(const fs::path& file, const UpdateFile& f) { return size_of(file) == f.size && sha256_file(file, nullptr) == f.sha256; }

fs::path file_of(const UpdateInfo& u, const UpdateFile& f) { return stage(u.build) / widen(f.name); }

Got fetch(const UpdateInfo& u, const std::function<bool(uint64_t, uint64_t)>& go_on, std::string* why) {
  std::error_code ec;
  const auto dir = stage(u.build);
  fs::create_directories(dir, ec);
  // Parts of videos that no version has any more.
  std::vector<fs::path> old;
  for (auto& e : fs::directory_iterator(folder(), ec))
    if (e.path().extension() == L".part" &&
        std::none_of(u.files.begin(), u.files.end(), [&](auto& f) { return part_of(u, f) == e.path(); }))
      old.push_back(e.path());
  for (auto& p : old) fs::remove(p, ec);

  std::vector<const UpdateFile*> todo;
  uint64_t done = 0, need = 0;
  const uint64_t total = u.total_bytes();
  for (auto& f : u.files) {
    const auto go = [&] { return go_on(done, total); };
    if (!go()) return Got::Stopped;
    const bool here = f.kind == UpdateFile::Media
                          ? same_video(file_of(u, f), f, go) || same_video(media_folder() / widen(f.name), f, go) || from_another(u, f, go)
                          : size_of(file_of(u, f)) == f.size && sha256_file(file_of(u, f), go) == f.sha256;
    if (here) {
      done += f.size;
      continue;
    }
    if (!go()) return Got::Stopped;
    fs::remove(file_of(u, f), ec);
    todo.push_back(&f);
    need += f.size - std::min(f.size, size_of(part_of(u, f)));
  }
  const auto room = fs::space(dir, ec);
  if (!ec && room.available < need + spare(need)) {
    *why = "There isn't enough free space on this drive. It needs " + format_bytes(need + spare(need)) + ".";
    return Got::Failed;
  }
  for (auto* f : todo) {
    bool full = false;
    const auto got = fetch_file(*f, part_of(u, *f), file_of(u, *f), [&](uint64_t n) { return go_on(done + n, total); }, &full, why);
    if (full) fs::remove_all(dir, ec);  // the room is needed more elsewhere
    if (got != Got::All) return got;
    done += f->size;
    log_info("update: {} is here ({})", f->name, format_bytes(f->size));
  }
  // Written last: a folder with its list in it is complete.
  if (!atomic_write(dir / L"update.json", format_update(u))) {
    *why = "The download couldn't be saved.";
    return Got::Failed;
  }
  // Only the videos of this version need remembering.
  if (auto known = checked(); !known.empty()) {
    nlohmann::json keep = nlohmann::json::object();
    for (auto& f : u.files)
      if (auto it = known.find(f.sha256); it != known.end()) keep[f.sha256] = *it;
    if (keep != known) atomic_write(checked_file(), keep.dump());
  }
  go_on(total, total);
  return Got::All;
}

std::optional<UpdateInfo> waiting(int build) {
  std::error_code ec;
  std::optional<UpdateInfo> best;
  for (auto& e : fs::directory_iterator(folder(), ec)) {
    const int b = folder_build(e.path());
    if (b <= build || (best && b < best->build)) continue;
    const auto text = read_file(e.path() / L"update.json");
    if (!text) continue;
    auto u = parse_update(*text);
    if (!u || u->build != b) continue;
    const bool all = std::all_of(u->files.begin(), u->files.end(), [&](auto& f) {
      return size_of(file_of(*u, f)) == f.size || (f.kind == UpdateFile::Media && size_of(media_folder() / widen(f.name)) == f.size);
    });
    if (all) best = std::move(u);
  }
  return best;
}

void place_media(const UpdateInfo& u) {
  std::error_code ec;
  const auto dir = media_folder();
  for (auto& f : u.files) {
    if (f.kind != UpdateFile::Media || !fs::exists(file_of(u, f), ec)) continue;
    fs::remove(dir / widen(f.name), ec);
    fs::rename(file_of(u, f), dir / widen(f.name), ec);
    if (ec) log_warn("update: {} couldn't be moved in: {}", f.name, ec.message());
  }
  std::vector<fs::path> old;
  for (auto& e : fs::directory_iterator(dir, ec))
    if (std::none_of(u.files.begin(), u.files.end(), [&](auto& f) {
          return f.kind == UpdateFile::Media && _wcsicmp(widen(f.name).c_str(), e.path().filename().c_str()) == 0;
        }))
      old.push_back(e.path());
  for (auto& p : old) fs::remove(p, ec);
}

void tidy(int build) {
  std::error_code ec;
  std::vector<fs::path> old;
  for (auto& e : fs::directory_iterator(folder(), ec))
    if (const int b = folder_build(e.path()); b > 0 && b <= build) old.push_back(e.path());
  for (auto& p : old) fs::remove_all(p, ec);  // the setup that just opened us may still be closing: next time then
}

static fs::path attempt_file() { return folder() / L"install.json"; }
InstallAttempt last_attempt() { return parse_attempt(read_file(attempt_file()).value_or("")); }
void save_attempt(const InstallAttempt& a) { atomic_write(attempt_file(), format_attempt(a)); }
void forget_attempt() {
  std::error_code ec;
  fs::remove(attempt_file(), ec);
}

int build_of(const fs::path& exe) {
  DWORD zero = 0;
  const DWORD n = GetFileVersionInfoSizeW(exe.c_str(), &zero);
  if (!n) return 0;
  std::string buf(n, '\0');
  VS_FIXEDFILEINFO* v = nullptr;
  UINT len = 0;
  if (!GetFileVersionInfoW(exe.c_str(), 0, n, buf.data()) || !VerQueryValueW(buf.data(), L"\\", (void**)&v, &len) || !v) return 0;
  return LOWORD(v->dwFileVersionLS);
}

fs::path installed_app() {
  wchar_t dir[MAX_PATH * 2];
  DWORD n = sizeof dir;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LobbyTapes", L"InstallLocation", RRF_RT_REG_SZ,
                   nullptr, dir, &n) != ERROR_SUCCESS)
    return {};
  const auto exe = fs::path(dir) / L"LobbyTapes.exe";
  std::error_code ec;
  return fs::exists(exe, ec) ? exe : fs::path();
}

bool start_install(const UpdateInfo& u, bool in_tray, bool leaving) {
  const auto* f = u.find(UpdateFile::Setup);
  if (!f || !matches(file_of(u, *f), *f)) {
    log_warn("update: build {} isn't complete any more, getting it again", u.build);
    std::error_code ec;
    fs::remove(stage(u.build) / L"update.json", ec);
    return false;
  }
  auto a = last_attempt();
  a.tries = a.build == u.build ? a.tries + 1 : 1;
  a.build = u.build;
  a.notes = u.notes;
  save_attempt(a);
  const auto exe = file_of(u, *f);
  std::wstring cmd = std::format(L"\"{}\" --install {}{}{}", exe.wstring(), u.build, in_tray ? L" --tray" : L"",
                                 leaving ? std::format(L" --wait {}", GetCurrentProcessId()) : std::wstring());
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &si, &pi)) {
    log_error("update: the setup didn't start ({})", GetLastError());
    return false;
  }
  AllowSetForegroundWindow(pi.dwProcessId);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  log_info("update: installing build {} (try {})", u.build, a.tries);
  return true;
}

}  // namespace gl::update
