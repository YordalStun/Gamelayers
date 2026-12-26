#include "theme_store.h"
#include <algorithm>
#include <format>
#include "gl/log.h"
#include "gl/version.h"
#include "guard.h"
#include "http.h"
#include "server_link.h"
#include "update_fetch.h"

namespace gl {
namespace {

// The same two places as the game packs: what everybody has, and the branch we work on while it's newer.
constexpr const char* kRefs[] = {"HEAD", "claude/elegant-bardeen-ut4kdd"};
constexpr int64_t kEvery = 6 * 3600'000;

HttpResult fetch(const std::string& ref, const std::string& file, int timeout_ms) {
  HttpRequest r;
  if (update::test_port()) {  // tests have a server on this PC
    r.host = L"127.0.0.1";
    r.port = update::test_port();
    r.plain_http = true;
    r.path = "/themes/" + file;
  } else {
    r.host = L"raw.githubusercontent.com";
    r.path = std::string(update::kRepo) + "/" + ref + "/themes/" + file;
  }
  r.timeout_ms = timeout_ms;
  return update::from_github(r);
}

std::vector<themes::File> all_files(const themes::Theme& t) {  // what you see first comes first, the moves between pages last
  auto l = t.files;
  for (auto& s : t.sounds) l.push_back(s.file);
  for (auto& m : t.moves) {
    l.push_back(m.file);
    if (!m.sound.name.empty()) l.push_back(m.sound);
  }
  return l;
}

std::string trouble(int status) {
  if (status == 0) return "GitHub can't be reached. This PC may be offline.";
  return std::format("GitHub answered with an error ({}). Try again in a few minutes.", status);
}

}  // namespace

ThemeStore::ThemeStore(fs::path folder) : dir_(std::move(folder)) {
  if (const auto x = themes::read_index(read_file(dir_ / L"index.json").value_or(""))) index_ = *x;
  from_ = trim(read_file(dir_ / L"from.txt").value_or(kRefs[0]));
  // A newer file that couldn't take its place because the old one was on the screen (get_file). Nothing is open yet now.
  for (auto& t : index_.themes)
    for (auto& f : all_files(t)) {
      const auto at = dir_ / widen(t.id) / widen(f.name), wait = dir_ / widen(t.id) / widen(f.name + ".new");
      std::error_code ec;
      if (!fs::exists(wait, ec)) continue;
      const auto sum = read_file(dir_ / widen(t.id) / widen(f.name + ".new.is"));
      if (fs::remove(dir_ / widen(t.id) / widen(f.name + ".is"), ec); !sum) { fs::remove(wait, ec); continue; }
      fs::rename(wait, at, ec);
      std::string why;
      if (!ec) atomic_write(dir_ / widen(t.id) / widen(f.name + ".is"), *sum, &why);
      fs::remove(dir_ / widen(t.id) / widen(f.name + ".new.is"), ec);
    }
  // What's here from the last time. A file with the right size was checked when it came.
  for (auto& t : index_.themes)
    for (auto& f : all_files(t)) {
      std::error_code ec;
      if (fs::file_size(dir_ / widen(t.id) / widen(f.name), ec) == (uintmax_t)f.size && !ec && read_file(dir_ / widen(t.id) / widen(f.name + ".is")).value_or("") == f.sha256)
        here_.insert(t.id + "/" + f.name + "/" + f.sha256);
    }
}

void ThemeStore::start(HWND notify, UINT msg) {
  hwnd_ = notify;
  msg_ = msg;
  th_ = std::thread([this] { guarded("themes", [this] { run(); }); });
}

void ThemeStore::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void ThemeStore::look(bool now) {
  std::lock_guard lk(mu_);
  if (looking_ || (looked_ms_ && steady_ms() - looked_ms_ < (now ? 30'000 : kEvery))) return;
  looking_ = true;
  jobs_.push_back({Job::Look, {}});
  cv_.notify_all();
}

void ThemeStore::get(const std::string& id) {
  {
    std::lock_guard lk(mu_);
    if (!busy_.insert(id).second) return;
    errors_.erase(id);
    percent_[id] = 0;
    jobs_.push_back({Job::Get, id});
    cv_.notify_all();
  }
  changed();
}

void ThemeStore::run() {
  for (;;) {
    Job j;
    {
      std::unique_lock lk(mu_);
      cv_.wait(lk, [&] { return stop_ || !jobs_.empty(); });
      if (stop_) return;
      j = jobs_.front();
      jobs_.erase(jobs_.begin());
    }
    guarded("themes", [&] { j.what == Job::Look ? look_now() : get_now(j.id); });
    {
      std::lock_guard lk(mu_);
      if (j.what == Job::Look) looking_ = false;
      else busy_.erase(j.id);
    }
    changed();
  }
}

void ThemeStore::look_now() {
  std::optional<themes::Index> best;
  std::string from, text;
  int status = 0;
  for (const char* ref : kRefs) {
    const auto r = fetch(ref, "index.json", 15'000);
    if (r.status && !status) status = r.status;
    if (r.status != 200) continue;
    auto x = themes::read_index(r.body);
    if (x && (!best || x->serial > best->serial)) { best = std::move(x); from = ref; text = r.body; }
    if (update::test_port()) break;
  }
  std::vector<themes::Theme> all;
  {
    std::lock_guard lk(mu_);
    if (!best) {
      error_ = trouble(status);
      log_warn("themes: no list ({})", status);
      looked_ms_ = steady_ms() - kEvery + 10 * 60'000;  // sooner than usual
      return;
    }
    looked_ms_ = steady_ms();
    error_.clear();
    index_ = std::move(*best);
    from_ = from;
    all = index_.themes;
    std::error_code ec;
    std::string err;
    fs::create_directories(dir_, ec);
    atomic_write(dir_ / L"index.json", text, &err);
    atomic_write(dir_ / L"from.txt", from, &err);
    log_info("themes: {} in the list (number {})", all.size(), index_.serial);
  }
  // One picture of each, so they can be shown and picked at once.
  for (auto& t : all)
    if (const auto* f = t.file("library.jpg")) {
      std::string why;
      if (!get_file(t, *f, &why)) log_warn("theme {}: {}", t.id, why);
      changed();
    }
}

bool ThemeStore::get_file(const themes::Theme& t, const themes::File& f, std::string* why) {
  const std::string key = t.id + "/" + f.name + "/" + f.sha256;
  std::string from;
  {
    std::lock_guard lk(mu_);
    if (stop_) return false;
    if (here_.contains(key)) return true;
    from = from_;
  }
  const auto r = fetch(from, t.id + "/" + f.name, 120'000);
  if (r.status != 200) { *why = trouble(r.status); return false; }
  if ((int64_t)r.body.size() != f.size || sha256_hex(r.body) != f.sha256) {
    std::lock_guard lk(mu_);
    looked_ms_ = 0;
    *why = "It was changed just now. Try again in a few minutes.";
    return false;
  }
  std::error_code ec;
  const auto dir = dir_ / widen(t.id);
  fs::create_directories(dir, ec);
  std::string busy;
  if (atomic_write(dir / widen(f.name), r.body, &busy)) atomic_write(dir / widen(f.name + ".is"), f.sha256, why);
  else {  // the old one is being shown: this one takes its place the next time the app starts
    if (!fs::exists(dir / widen(f.name), ec)) { *why = busy; return false; }
    if (!atomic_write(dir / widen(f.name + ".new"), r.body, why) || !atomic_write(dir / widen(f.name + ".new.is"), f.sha256, why)) return false;
    log_info("theme {}: {} is in use, the new one waits for the next start", t.id, f.name);
  }
  std::lock_guard lk(mu_);
  here_.insert(key);
  return true;
}

void ThemeStore::get_now(const std::string& id) {
  std::optional<themes::Theme> t;
  {
    std::lock_guard lk(mu_);
    for (auto& x : index_.themes) if (x.id == id) t = x;
  }
  std::string why = "It isn't in the list.";
  bool ok = t.has_value();
  int64_t done = 0;
  if (t)
    for (auto& f : all_files(*t)) {  // in the list's order: the page you see first comes first
      if (!(ok = get_file(*t, f, &why))) break;
      done += f.size;
      {
        std::lock_guard lk(mu_);
        percent_[id] = (int)(done * 100 / std::max<int64_t>(1, t->size()));
      }
      changed();
    }
  std::lock_guard lk(mu_);
  if (stop_) return;
  if (ok) log_info("theme {} {} is here", id, t->version);
  else {
    errors_[id] = why;
    log_warn("theme {}: {}", id, why);
  }
}

ThemeStore::Item ThemeStore::describe(const themes::Theme& t) const {
  Item i;
  static_cast<themes::Theme&>(i) = t;
  i.folder = dir_ / widen(t.id);
  auto has = [&](const themes::File& f) { return here_.contains(t.id + "/" + f.name + "/" + f.sha256); };
  const auto files = all_files(t);
  i.pages = (int)std::count_if(t.files.begin(), t.files.end(), has);
  i.whole = std::all_of(files.begin(), files.end(), has);
  std::erase_if(i.moves, [&](auto& m) { return !has(m.file); });  // only the ones that are here
  for (auto& m : i.moves) if (!m.sound.name.empty() && !has(m.sound)) m.sound = {};
  std::erase_if(i.sounds, [&](auto& s) { return !has(s.file); });
  const auto* f = t.file("library.jpg");
  i.shows = f && has(*f);
  i.busy = busy_.contains(t.id);
  i.needs_app = t.min_build > std::max(this_build().build, 1);
  if (const auto p = percent_.find(t.id); p != percent_.end()) i.percent = p->second;
  if (const auto e = errors_.find(t.id); e != errors_.end()) i.error = e->second;
  return i;
}

std::vector<ThemeStore::Item> ThemeStore::list() const {
  std::lock_guard lk(mu_);
  std::vector<Item> l;
  for (auto& t : index_.themes) l.push_back(describe(t));
  return l;
}

std::optional<ThemeStore::Item> ThemeStore::item(const std::string& id) const {
  std::lock_guard lk(mu_);
  for (auto& t : index_.themes) if (t.id == id) return describe(t);
  return std::nullopt;
}

std::string ThemeStore::error() const {
  std::lock_guard lk(mu_);
  return index_.themes.empty() ? error_ : "";
}

}  // namespace gl
