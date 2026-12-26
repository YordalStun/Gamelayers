#include "versions.h"
#include <algorithm>
#include <chrono>
#include <thread>
#include <nlohmann/json.hpp>
#include "db.h"
#include "gl/log.h"
#include "sysinfo.h"

namespace gl::server {
using nlohmann::json;

namespace {
constexpr int kTries = 2;  // starts a new version gets, when the machine went off in between
constexpr const char* kDb = "gamelayers.db";
constexpr const char* kDbKept = "gamelayers.db.before-update";

// Something (a virus scanner, mostly) may be looking at a file that was just written.
bool move_file(const fs::path& from, const fs::path& to, std::string* why = nullptr) {
  std::error_code ec;
  for (int i = 0; i < 20; ++i) {
    fs::rename(from, to, ec);
    if (!ec) return true;
#ifndef _WIN32
    break;
#endif
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
  }
  if (why) *why = from.filename().string() + ": " + ec.message();
  return false;
}

std::vector<fs::path> names_in(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(dir, ec)) out.push_back(e.path().filename());
  return out;
}
std::string schema_of(const fs::path& file) {
  try {
    db::Db d(file.string());
    return d.get_setting("schema").value_or("");
  } catch (const std::exception&) { return "?"; }
}
}  // namespace

Versions::Versions(fs::path home, fs::path data) : home_(std::move(home)), data_(std::move(data)) {}

fs::path Versions::home_for(const fs::path& data_dir) {
#ifdef _WIN32
  (void)data_dir;
  return program_dir();
#else
  return data_dir / "program";
#endif
}

fs::path Versions::incoming(int build) const { return dir() / std::to_string(build); }

VersionState Versions::load() const {
  VersionState s;
  const json j = json::parse(read_file(dir() / "state.json").value_or(""), nullptr, false);
  if (!j.is_object()) return s;
  try {
    s.build = j.value("build", 0);
    s.from = j.value("from", 0);
    s.old = j.value("old", std::string());
    s.trial = j.value("trial", false);
    s.tries = j.value("tries", 0);
    s.next = j.value("next", 0);
    s.bad = j.value("bad", std::vector<int>{});
    s.failed = j.value("failed", 0);
    s.told = j.value("told", true);
  } catch (const json::exception&) { return {}; }
  return s;
}

void Versions::save(const VersionState& s) const {
  std::error_code ec;
  fs::create_directories(dir(), ec);
  std::string err;
  if (!atomic_write(dir() / "state.json", json{{"build", s.build}, {"from", s.from}, {"old", s.old}, {"trial", s.trial}, {"tries", s.tries},
                                               {"next", s.next}, {"bad", s.bad}, {"failed", s.failed}, {"told", s.told}}.dump(2), &err))
    log_error("update: the state couldn't be saved: {}", err);
}

bool Versions::writable(std::string* err) const {
  std::error_code ec;
  fs::create_directories(dir(), ec);
  const auto probe = dir() / "probe", beside = home_ / "gl-update-probe";
  const bool ok = !ec && atomic_write(probe, "x") && atomic_write(beside, "x");
  fs::remove(probe, ec);
  fs::remove(beside, ec);
  if (!ok && err) *err = "The server isn't allowed to write in its own folder (" + home_.string() + "), so it can't update itself.";
  return ok;
}

// ---------------------------------------------------------------- by the running server

void Versions::ready(int build) {
  auto s = load();
  s.next = build;
  save(s);
}

void Versions::confirm(int build) {
  auto s = load();
  if (!s.trial || s.build != build) return;
  s.trial = false;
  s.tries = 0;
  s.failed = 0;
  s.told = false;
  s.old.clear();
  std::erase_if(s.bad, [&](int b) { return b <= build; });
  save(s);
  tidy(s);
  std::error_code ec;
  fs::remove(data_ / kDbKept, ec);
}

void Versions::forgive(int build) {
  auto s = load();
  if (std::erase(s.bad, build)) save(s);
}

void Versions::set_told() {
  auto s = load();
  s.told = true;
  save(s);
}

// ---------------------------------------------------------------- by the program that starts it

void Versions::begin(int own) {
  std::error_code ec;
  if (!fs::exists(dir() / "state.json", ec)) return;
  auto s = load();
  if (cut_off(s)) {
    log_warn("update: putting build {} in place was cut off", s.build);
    take_back();
    return;
  }
#ifdef _WIN32
  const bool by_hand = s.build != own;  // this program is the one in home
#else
  const bool by_hand = s.build && (own >= s.build || !fs::exists(exe(), ec));
#endif
  if (s.build && by_hand) {
    log_info("update: build {} was put in by hand, build {} isn't used any more", own, s.build);
#ifndef _WIN32
    for (auto& n : names_in(home_)) if (n != "update") fs::remove_all(home_ / n, ec);
#endif
    s.build = s.from = s.tries = 0;
    s.trial = false;
    s.old.clear();
  }
  if (s.next && s.next <= std::max(own, s.build)) s.next = 0;
  save(s);
  if (!s.trial) tidy(s);
}

// The machine went off while files were being moved. The program itself goes last, so it tells.
bool Versions::cut_off(const VersionState& s) const {
  std::error_code ec;
  if (!s.trial) return false;
#ifdef _WIN32
  const bool had_one = true;
#else
  const bool had_one = s.from > 0;
#endif
  return !fs::exists(exe(), ec) || (had_one && !fs::exists(dir() / s.old / kServerFile, ec));
}

void Versions::settle() {
  auto s = load();
  if (s.trial && s.tries >= kTries) {
    take_back();
    s = load();
  }
  if (!s.next) return;
  const int build = s.next;
  s.next = 0;
  if (swap_in(s, build)) return;
  s = load();
  s.next = 0;
  if (std::find(s.bad.begin(), s.bad.end(), build) == s.bad.end()) s.bad.push_back(build);
  s.failed = build;
  s.told = false;
  save(s);
}

bool Versions::elsewhere() const {
#ifdef _WIN32
  return moved_;
#else
  return load().build > 0;
#endif
}

void Versions::starting() {
  auto s = load();
  if (!s.trial) return;
  ++s.tries;
  save(s);
}

bool Versions::swap_in(VersionState& s, int build) {
  std::error_code ec;
  const auto in = incoming(build);
  if (!fs::exists(in / kServerFile, ec)) return false;
  const std::string old = "old-" + std::to_string(unix_ms());
  fs::create_directories(dir() / old, ec);
  if (ec) { log_error("update: no folder for the old version: {}", ec.message()); return false; }
  keep_database();
  // On disk first, so that being cut off anywhere below can still be undone.
  s.from = s.build;
  s.build = build;
  s.old = old;
  s.trial = true;
  s.tries = 0;
  save(s);
  std::string why;
  bool ok = true;
  auto names = names_in(in);
  std::stable_partition(names.begin(), names.end(), [](const fs::path& n) { return n != kServerFile; });  // the program last
  for (auto& n : names) {
    if (fs::exists(home_ / n, ec) && !(ok = move_file(home_ / n, dir() / old / n, &why))) break;
    if (!(ok = move_file(in / n, home_ / n, &why))) break;
  }
  moved_ = true;
  if (!ok) {
    log_error("update: build {} couldn't be put in place: {}", build, why);
    take_back();
    return false;
  }
  fs::remove_all(in, ec);
  log_info("update: build {} is in place", build);
  return true;
}

void Versions::take_back() {
  auto s = load();
  if (!s.trial) return;
  std::error_code ec;
  const auto old = dir() / s.old;
  // A program that still runs can be moved but not deleted, so what goes out is moved aside.
  const auto out = dir() / ("old-" + std::to_string(unix_ms()) + "-bad");
  fs::create_directories(out, ec);
#ifndef _WIN32
  if (!s.from)  // nothing was there before the first update
    for (auto& n : names_in(home_)) if (n != "update") move_file(home_ / n, out / n);
#endif
  for (auto& n : names_in(old)) {
    std::string why;
    if (fs::exists(home_ / n, ec)) move_file(home_ / n, out / n);
    if (!move_file(old / n, home_ / n, &why)) log_error("update: {}", why);
  }
  restore_database();
  log_warn("update: build {} didn't run, going back", s.build);
  if (std::find(s.bad.begin(), s.bad.end(), s.build) == s.bad.end()) s.bad.push_back(s.build);
  s.failed = s.build;
  s.build = s.from;
  s.from = 0;
  s.old.clear();
  s.trial = false;
  s.tries = 0;
  s.told = false;
  moved_ = true;
  save(s);
  tidy(s);
}

// ---------------------------------------------------------------- the database

void Versions::keep_database() const {
  std::error_code ec;
  const auto kept = data_ / kDbKept;
  fs::remove(kept, ec);
  if (!fs::exists(data_ / kDb, ec)) return;
  try {
    db::Db d((data_ / kDb).string());
    d.run("VACUUM INTO ?", {kept.string()});
    fs::permissions(kept, fs::perms::owner_read | fs::perms::owner_write, ec);
  } catch (const std::exception& e) { log_warn("update: no copy of the database: {}", e.what()); }
}

// Only when the newer version changed the layout: otherwise what happened since then stays.
void Versions::restore_database() const {
  std::error_code ec;
  const auto kept = data_ / kDbKept, now = data_ / kDb;
  if (!fs::exists(kept, ec)) return;
  if (schema_of(now) != schema_of(kept)) {
    for (const char* end : {"-wal", "-shm"}) fs::remove(now.string() + end, ec);
    if (move_file(kept, now)) log_warn("update: the database is back to before the update");
  }
  fs::remove(kept, ec);
}

void Versions::tidy(const VersionState& s) const {
  std::error_code ec;
  for (auto& n : names_in(dir())) {
    const auto t = n.string();
    if (t == "state.json" || t == s.old || (s.next && t == std::to_string(s.next))) continue;
    fs::remove_all(dir() / n, ec);  // a program that still runs stays until the next time
  }
}

}  // namespace gl::server
