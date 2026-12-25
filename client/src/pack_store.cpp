#include "pack_store.h"
#include <algorithm>
#include <format>
#include "gl/log.h"
#include "gl/packs.h"
#include "gl/util.h"
#include "gl/version.h"
#include "guard.h"
#include "http.h"
#include "pack_adapter.h"
#include "paths.h"
#include "server_link.h"
#include "update_fetch.h"

namespace gl {
using nlohmann::json;
namespace {

// The packs folder of our repository. The branch we work on comes first in line only while its list is
// newer than the one everybody has.
constexpr const char* kRefs[] = {"HEAD", "claude/elegant-bardeen-ut4kdd"};
constexpr int64_t kEvery = 6 * 3600'000;

HttpResult fetch(const std::string& ref, const std::string& file) {
  HttpRequest r;
  if (update::test_port()) {  // tests have a server on this PC
    r.host = L"127.0.0.1";
    r.port = update::test_port();
    r.plain_http = true;
    r.path = "/packs/" + file;
  } else {
    r.host = L"raw.githubusercontent.com";
    r.path = std::string(update::kRepo) + "/" + ref + "/packs/" + file;
  }
  r.timeout_ms = 15'000;
  return update::from_github(r);
}

std::string trouble(int status) {
  if (status == 0) return "GitHub can't be reached. This PC may be offline.";
  if (status == 404) return "It isn't there any more. Look again in a few minutes.";
  return std::format("GitHub answered with an error ({}). Try again in a few minutes.", status);
}

}  // namespace

PackStore::PackStore(fs::path folder, const fs::path& test_packs) : dir_(std::move(folder)), user_(user_places()) {
  user_["app"] = paths::exe_dir();  // our own add-ons are here; packs can't name this place
  load();
  if (!test_packs.empty())
    if (const auto x = packs::read_index(read_file(test_packs / L"index.json").value_or(""))) index_ = *x;
}

void PackStore::load() {
  state_ = json::parse(read_file(dir_ / L"state.json").value_or(""), nullptr, false);
  if (!state_.is_object()) state_ = json::object();
  if (!state_.contains("token") || !state_["token"].is_string()) state_["token"] = random_hex(16);
  if (const auto x = packs::read_index(read_file(dir_ / L"index.json").value_or(""))) index_ = *x;
  from_ = state_.contains("from") && state_["from"].is_string() ? state_["from"].get<std::string>() : kRefs[0];
  std::error_code ec;
  for (fs::directory_iterator d(dir_, ec), end; !ec && d != end; d.increment(ec)) {
    std::error_code e2;
    if (!d->is_directory(e2)) continue;
    const auto text = read_file(d->path() / L"pack.json");
    if (!text) continue;
    std::string why;
    auto p = packs::read_pack(std::string_view(*text), &why);
    if (p && widen(p->id) == d->path().filename().wstring()) here_[p->id] = std::move(*p);
    else log_warn("pack {}: {}", narrow(d->path().filename().wstring()), why);
  }
}

void PackStore::save_state() {
  std::error_code ec;
  fs::create_directories(dir_, ec);
  std::string err;
  if (!atomic_write(dir_ / L"state.json", state_.dump(2), &err)) log_warn("packs: couldn't save: {}", err);
}

void PackStore::start(HWND notify, UINT msg) {
  hwnd_ = notify;
  msg_ = msg;
  th_ = std::thread([this] { guarded("game pack store", [this] { run(); }); });
}

void PackStore::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void PackStore::look(bool now) {
  std::lock_guard lk(mu_);
  if (looking_ || (looked_ms_ && steady_ms() - looked_ms_ < (now ? 30'000 : kEvery))) return;
  looking_ = true;
  jobs_.push_back({Job::Look, {}});
  cv_.notify_all();
}

void PackStore::get(const std::string& id) {
  {
    std::lock_guard lk(mu_);
    if (!busy_.insert(id).second) return;
    errors_.erase(id);
    jobs_.push_back({Job::Get, id});
    cv_.notify_all();
  }
  changed();
}

void PackStore::run() {
  for (;;) {
    Job j;
    {
      std::unique_lock lk(mu_);
      cv_.wait(lk, [&] { return stop_ || !jobs_.empty(); });
      if (stop_) return;
      j = jobs_.front();
      jobs_.erase(jobs_.begin());
    }
    guarded("game packs", [&] { j.what == Job::Look ? look_now() : get_now(j.id); });
    {
      std::lock_guard lk(mu_);
      if (j.what == Job::Look) looking_ = false;
      else busy_.erase(j.id);
    }
    changed();
  }
}

void PackStore::look_now() {
  std::optional<packs::PackIndex> best;
  std::string from, text;
  int status = 0;
  for (const char* ref : kRefs) {
    const auto r = fetch(ref, "index.json");
    if (r.status && !status) status = r.status;
    if (r.status != 200) continue;
    auto x = packs::read_index(r.body);
    if (x && (!best || x->serial > best->serial)) { best = std::move(x); from = ref; text = r.body; }
    if (update::test_port()) break;
  }
  std::vector<std::string> old;
  {
    std::lock_guard lk(mu_);
    if (!best) {
      error_ = trouble(status);
      log_warn("packs: no list ({})", status);
      looked_ms_ = steady_ms() - kEvery + 10 * 60'000;  // sooner than usual
      return;
    }
    looked_ms_ = steady_ms();
    error_.clear();
    index_ = std::move(*best);
    from_ = from;
    state_["from"] = from;
    save_state();
    std::string err;
    atomic_write(dir_ / L"index.json", text, &err);
    log_info("packs: {} in the list (number {})", index_.packs.size(), index_.serial);
    // The ones on this PC stay up to date by themselves.
    for (auto& p : index_.packs)
      if (auto h = here_.find(p.id); h != here_.end() && h->second.version < p.version && p.min_build <= std::max(this_build().build, 1)) old.push_back(p.id);
  }
  for (auto& id : old) get(id);
}

void PackStore::get_now(const std::string& id) {
  std::optional<packs::StorePack> want;
  std::string from;
  {
    std::lock_guard lk(mu_);
    for (auto& p : index_.packs) if (p.id == id) want = p;
    from = from_;
  }
  auto fail = [&](std::string why) {
    log_warn("pack {}: {}", id, why);
    std::lock_guard lk(mu_);
    errors_[id] = std::move(why);
  };
  if (!want) return fail("It isn't in the list.");
  const auto r = fetch(from, id + "/pack.json");
  if (r.status != 200) return fail(trouble(r.status));
  // Exactly the one in the list, or nothing: GitHub can be a few minutes behind itself.
  if ((int64_t)r.body.size() != want->size || sha256_hex(r.body) != want->sha256) {
    std::lock_guard lk(mu_);
    looked_ms_ = 0;
    errors_[id] = "It was changed just now. Try again in a few minutes.";
    return;
  }
  std::string why;
  auto p = packs::read_pack(std::string_view(r.body), &why);
  if (!p || p->id != id) return fail("This version of Lobby Tapes can't read it. Update the app first.");
  std::error_code ec;
  fs::create_directories(dir_ / widen(id), ec);
  if (!atomic_write(dir_ / widen(id) / L"pack.json", r.body, &why)) return fail("It couldn't be saved: " + why);
  log_info("pack {} {} is here", id, p->version);
  {
    std::lock_guard lk(mu_);
    here_[id] = *p;
    if (!state_["offered"].is_array()) state_["offered"] = json::array();
    if (std::find(state_["offered"].begin(), state_["offered"].end(), id) == state_["offered"].end()) state_["offered"].push_back(id);
    save_state();
  }
  switch_on(*p);
}

void PackStore::remove(const std::string& id) {
  std::optional<packs::Pack2> p;
  packs::Places places = user_;
  std::string token;
  {
    std::lock_guard lk(mu_);
    const auto h = here_.find(id);
    if (h == here_.end()) return;
    p = std::move(h->second);
    here_.erase(h);
    errors_.erase(id);
    token = state_["token"];
    if (state_["exe"].is_object() && state_["exe"].contains(id)) places = packs::places_for_game(widen(state_["exe"][id].get<std::string>()), user_);
    std::error_code ec;
    fs::remove(dir_ / widen(id) / L"pack.json", ec);
    fs::remove(dir_ / widen(id), ec);
  }
  for (auto& s : p->setup) packs::undo_setup(s, places, token);
  log_info("pack {} is gone", id);
  changed();
}

PackStore::Item PackStore::describe(const packs::StorePack& p) const {
  Item i;
  static_cast<packs::StorePack&>(i) = p;
  const auto h = here_.find(p.id);
  i.here = h != here_.end();
  i.newer = i.here && h->second.version < p.version;
  i.busy = busy_.contains(p.id);
  i.needs_app = p.min_build > std::max(this_build().build, 1);
  if (auto e = errors_.find(p.id); e != errors_.end()) i.error = e->second;
  return i;
}

PackStore::List PackStore::list() const {
  std::lock_guard lk(mu_);
  List l;
  l.looking = looking_;
  for (auto& p : packs::all()) {  // the two that come with the app
    Item i;
    i.id = p.id;
    i.name = p.name;
    i.tells = p.id == "lol" ? "Kills, multikills, dragons, towers, win or loss" : "Kills, aces, deaths, bombs and rounds";
    i.here = i.built_in = true;
    l.packs.push_back(std::move(i));
  }
  for (auto& p : index_.packs) l.packs.push_back(describe(p));
  // One that's only on this PC (it went from the list) can still be removed.
  for (auto& [id, p] : here_)
    if (std::none_of(index_.packs.begin(), index_.packs.end(), [&](auto& x) { return x.id == id; })) {
      Item i;
      i.id = id, i.name = p.name, i.tells = p.tells, i.version = p.version, i.here = true;
      l.packs.push_back(std::move(i));
    }
  std::sort(l.packs.begin(), l.packs.end(), [](auto& a, auto& b) { return to_lower(a.name) < to_lower(b.name); });
  if (index_.packs.empty()) l.error = error_;
  return l;
}

std::optional<PackStore::Item> PackStore::item(const std::string& id) const {
  for (auto& i : list().packs) if (i.id == id) return i;
  return std::nullopt;
}

std::optional<packs::Pack2> PackStore::pack(const std::string& id) const {
  std::lock_guard lk(mu_);
  const auto h = here_.find(id);
  return h == here_.end() ? std::nullopt : std::optional(h->second);
}

std::optional<packs::Pack2> PackStore::for_game(const std::string& exe, const std::string& title, const std::string& name) const {
  std::lock_guard lk(mu_);
  for (auto& [id, p] : here_) if (packs::runs(p.runs, exe, title, name)) return p;
  return std::nullopt;
}

std::unique_ptr<GameAdapter> PackStore::connect(const packs::Pack2& p) const {
  std::lock_guard lk(mu_);
  packs::Places places = user_;
  if (const auto e = state_.find("exe"); e != state_.end() && e->is_object() && e->contains(p.id)) places = packs::places_for_game(widen((*e)[p.id].get<std::string>()), user_);
  std::map<std::string, std::string> a;
  if (const auto s = state_.find("answers"); s != state_.end() && s->is_object() && s->contains(p.id))
    for (auto& [k, v] : (*s)[p.id].items()) if (v.is_string()) a[k] = v.get<std::string>();
  return std::make_unique<PackAdapter>(p, std::move(a), std::move(places), state_["token"].get<std::string>());
}

void PackStore::seen(const std::string& id, const std::wstring& exe) {
  std::lock_guard lk(mu_);
  const std::string path = narrow(exe);
  if (!state_["exe"].is_object()) state_["exe"] = json::object();
  if (state_["exe"].contains(id) && state_["exe"][id] == path) return;
  state_["exe"][id] = path;
  save_state();
}

bool PackStore::waits_for_game(const packs::Pack2& p) const {
  std::lock_guard lk(mu_);
  const bool known = state_.contains("exe") && state_["exe"].is_object() && state_["exe"].contains(p.id);
  return !known && std::any_of(p.setup.begin(), p.setup.end(), [](auto& s) { return s.value("file", "").rfind("{game", 0) == 0 || s.value("kind", "") == "add_on"; });
}

bool PackStore::switch_on(const packs::Pack2& p) {
  packs::Places places = user_;
  std::string token;
  {
    std::lock_guard lk(mu_);
    token = state_["token"];
    if (state_["exe"].is_object() && state_["exe"].contains(p.id)) places = packs::places_for_game(widen(state_["exe"][p.id].get<std::string>()), user_);
    save_state();  // the token goes into the game's file: it has to stay the same
  }
  bool any = false;
  for (auto& s : p.setup) {
    const auto r = packs::apply_setup(s, places, token);
    if (r.what == packs::SetupResult::Done) { any = true; log_info("pack {}: switched on in {}", p.id, r.file); }
    else if (r.what == packs::SetupResult::Failed) log_warn("pack {}: {}: {}", p.id, r.file, r.error);
  }
  return any;
}

std::optional<PackStore::Item> PackStore::offer(const std::string& exe, const std::string& title, const std::string& name) const {
  std::lock_guard lk(mu_);
  const auto* p = packs::for_game(index_.packs, exe, title, name);
  if (!p || here_.contains(p->id)) return std::nullopt;
  if (const auto o = state_.find("offered"); o != state_.end() && o->is_array() && std::find(o->begin(), o->end(), p->id) != o->end()) return std::nullopt;
  const auto i = describe(*p);
  return i.needs_app ? std::nullopt : std::optional(i);
}

void PackStore::offered(const std::string& id) {
  std::lock_guard lk(mu_);
  if (!state_["offered"].is_array()) state_["offered"] = json::array();
  if (std::find(state_["offered"].begin(), state_["offered"].end(), id) != state_["offered"].end()) return;
  state_["offered"].push_back(id);
  save_state();
}

int64_t PackStore::heard(const std::string& id) const {
  std::lock_guard lk(mu_);
  const auto h = state_.find("heard");
  return h != state_.end() && h->is_object() && h->contains(id) && (*h)[id].is_number() ? (*h)[id].get<int64_t>() : 0;
}

void PackStore::heard_now(const std::string& id) {
  std::lock_guard lk(mu_);
  if (!state_["heard"].is_object()) state_["heard"] = json::object();
  state_["heard"][id] = unix_ms();
  save_state();
}

std::map<std::string, std::string> PackStore::answers(const std::string& id) const {
  std::lock_guard lk(mu_);
  std::map<std::string, std::string> a;
  if (const auto s = state_.find("answers"); s != state_.end() && s->is_object() && s->contains(id))
    for (auto& [k, v] : (*s)[id].items()) if (v.is_string()) a[k] = v.get<std::string>();
  return a;
}

void PackStore::answer(const std::string& id, const std::string& name, const std::string& text) {
  std::lock_guard lk(mu_);
  if (!state_["answers"].is_object()) state_["answers"] = json::object();
  state_["answers"][id][name] = safe_utf8(trim(text)).substr(0, 100);
  save_state();
}

}  // namespace gl
