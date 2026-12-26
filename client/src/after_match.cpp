#include "after_match.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <nlohmann/json.hpp>
#include "gl/deadlock.h"
#include "gl/games.h"
#include "gl/highlights.h"
#include "gl/log.h"
#include "gl/pack_engine.h"
#include "gl/session.h"
#include "guard.h"
#include "http.h"
#include "pack_store.h"
#include "update_fetch.h"

namespace gl {
using nlohmann::json;
namespace {

constexpr int64_t kMinute = 60'000, kHour = 60 * kMinute, kDay = 24 * kHour;
constexpr int64_t kKeepAsking = 3 * kDay;    // after that it isn't coming any more
constexpr int64_t kFromBefore = 14 * kDay;   // recordings from before the pack was here count too, this far back
constexpr const char* kSite = ".deadlock-api.com";

HttpResult ask(const std::string& path, const json& body = nullptr) {
  HttpRequest r;
  r.host = L"api.deadlock-api.com";
  r.path = path;
  r.timeout_ms = 30'000;
  if (update::test_port()) {  // tests have a server on this PC
    r.host = L"127.0.0.1";
    r.port = update::test_port();
    r.plain_http = true;
    r.path = "/deadlock" + path;
  }
  if (!body.is_null()) r.method = "POST", r.body = body.dump();
  return http(r);
}

std::string text(const json& j, const char* key) {
  return j.is_object() && j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}

// The answer to a question lies at an address of theirs. Nobody else's is ever fetched.
HttpResult fetch_answer(const std::string& url) {
  HttpResult none;
  if (update::test_port()) return url.rfind("/deadlock/", 0) == 0 ? ask(url.substr(9)) : none;
  if (url.rfind("https://", 0) != 0) return none;
  const auto slash = url.find('/', 8);
  if (slash == std::string::npos) return none;
  const std::string host = url.substr(8, slash - 8), site = kSite;
  if (host.size() <= site.size() || host.substr(host.size() - site.size()) != site || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos) return none;
  HttpRequest r;
  r.host = widen(host);
  r.path = url.substr(slash);
  r.timeout_ms = 20'000;
  return http(r);
}

}  // namespace

int64_t AfterMatch::steam_account() {
  DWORD v = 0, n = sizeof v;
  return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", RRF_RT_REG_DWORD, nullptr, &v, &n) == ERROR_SUCCESS ? (int64_t)v : 0;
}

void AfterMatch::start(HWND notify, UINT msg, PackStore* packs, MatchFolders folders) {
  hwnd_ = notify, msg_ = msg, packs_ = packs, folders_ = std::move(folders);
  stop_ = false;
  th_ = std::thread([this] { run(); });
}

void AfterMatch::stop() {
  { std::lock_guard lk(mu_); stop_ = true; }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void AfterMatch::wake() {
  { std::lock_guard lk(mu_); woken_ = true; next_.clear(); }
  cv_.notify_all();
}

void AfterMatch::set_folders(MatchFolders folders) {
  std::lock_guard lk(mu_);
  folders_ = std::move(folders);
}

void AfterMatch::run() {
  for (;;) {
    {
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, std::chrono::seconds(45), [&] { return stop_ || woken_; });
      if (stop_) return;
      woken_ = false;
    }
    guarded("moments after the match", [&] { look(); });
  }
}

void AfterMatch::look() {
  if (held()) return;
  const auto pack = packs_->pack("deadlock");
  if (!pack || pack->after != "deadlock-api") return;
  double server_s = 35.5;
  for (auto& [name, how] : pack->from) if (how.contains("server_s")) server_s = how["server_s"].get<double>();
  MatchFolders folders;
  { std::lock_guard lk(mu_); folders = folders_; }
  for (const auto& dir : match_dirs(folders)) {
    if (held()) return;
    const auto s = load_session(dir / L"session.json");
    if (!s) continue;
    const auto began = parse_utc_iso(s->started_utc);
    if (!began) continue;
    if (unix_ms() - *began > kFromBefore) break;  // newest first: the rest is older still
    if (s->state == SessionState::Recording || s->files.empty() || s->game_id != games::slug(pack->name)) continue;
    const json after = s->extra.contains("after") && s->extra["after"].is_object() ? s->extra["after"] : json::object();
    if (text(after, "state") == "done") continue;
    int64_t account = after.contains("account") && after["account"].is_number_integer() ? after["account"].get<int64_t>() : 0;
    if (!account) account = steam_account();
    if (!account) continue;
    const int64_t now = steady_ms(), ago = unix_ms() - (*began + s->duration_ms());
    {
      std::lock_guard lk(mu_);
      if (const auto n = next_.find(s->id); n != next_.end() && now < n->second) continue;
      next_[s->id] = now + std::clamp<int64_t>(ago / 4, kMinute, kHour);
    }
    std::wstring said;
    const Did did = deadlock(dir, *s, server_s, account, &said);
    if (did == Did::Wrote && hwnd_) PostMessageW(hwnd_, msg_, 0, reinterpret_cast<LPARAM>(new std::wstring(ago < 12 * kHour ? said : L"")));
  }
}

std::string AfterMatch::hero(int64_t id) {
  if (const auto h = heroes_.find(id); h != heroes_.end()) return h->second;
  const auto r = ask(std::format("/v1/assets/heroes/{}", id));
  const std::string name = r.status == 200 ? safe_utf8(text(json::parse(r.body, nullptr, false), "name")).substr(0, 40) : "";
  if (r.status == 200 || r.status == 404) heroes_[id] = name;
  return name;
}

AfterMatch::Did AfterMatch::deadlock(const fs::path& dir, const Session& s, double server_s, int64_t account, std::wstring* said) {
  const int64_t began = *parse_utc_iso(s.started_utc), length = s.duration_ms(), ended = began + length, ago = unix_ms() - ended;
  const auto r = ask(std::format("/v1/players/{}/match-history", account));
  if (r.status != 200) {
    log_info("deadlock: no match history yet ({}{})", r.status, r.error.empty() ? "" : ", " + r.error);
    return Did::Later;
  }
  const auto matches = deadlock::during(json::parse(r.body, nullptr, false), began, ended, server_s);
  const json before = s.extra.contains("after") && s.extra["after"].is_object() ? s.extra["after"] : json::object();
  const json had = before.value("matches", json::array());

  std::vector<Marker> marks;
  std::vector<packs::SharedMoment> shared;
  json ids = json::array();
  std::string who;
  int64_t kills = 0, deaths = 0, assists = 0;
  int won = 0, lost = 0;
  bool missing = false;
  for (auto& m : matches) {
    if (held()) return Did::Later;
    const auto a = ask(std::format("/v1/matches/{}/metadata", m.id));
    if (a.status != 200) { missing = true; continue; }
    // Where the match clock starts: in the match's own replay, which they can look into.
    if (!clocks_.contains(m.id)) {
      auto q = ask("/v1/matches/demo/query", {{"match_id", m.id}, {"query", deadlock::clock_question()}, {"format", "ndjson"}});
      std::string job = text(json::parse(q.body, nullptr, false), "job_id");
      if (job.empty() || job.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz-") != std::string::npos) job.clear();
      for (int i = 0; i < 25 && !job.empty() && !held(); ++i) {
        const auto st = json::parse(ask("/v1/matches/demo/query/" + job).body, nullptr, false);
        if (text(st, "status") == "failed") break;
        if (text(st, "status") == "done") {
          if (const auto f = fetch_answer(text(st, "result_url")); f.status == 200) if (const auto g = deadlock::clock_answer(f.body)) clocks_[m.id] = *g;
          break;
        }
        for (int k = 0; k < 30 && !held(); ++k) Sleep(100);
      }
    }
    const int64_t server = m.start_s * 1000 + (int64_t)std::llround(server_s * 1000) - began;  // on the recording's clock
    std::optional<int64_t> zero;
    if (const auto c = clocks_.find(m.id); c != clocks_.end()) zero = server + (int64_t)std::llround(c->second * 1000);
    else if (ago < kDay) { missing = true; continue; }  // its replay may still come
    const auto got = deadlock::read_match(json::parse(a.body, nullptr, false), account, zero, length);
    if (!got) { missing = true; continue; }
    marks.insert(marks.end(), got->marks.begin(), got->marks.end());
    // The same for everybody in it, so friends' recordings fit together to the split second.
    shared.push_back({std::format("server {}", m.id), server, 0});
    ids.push_back(m.id);
    kills += got->kills, deaths += got->deaths, assists += got->assists;
    if (got->won) (*got->won ? won : lost)++;
    if (const auto h = hero(got->hero); !h.empty() && who.find(h) == std::string::npos) who += (who.empty() ? "" : ", ") + h;
  }
  // The last match can take longer than the ones before it.
  const bool all = !missing && !matches.empty() && (matches.back().start_s + matches.back().duration_s + 60) * 1000 > ended - 10 * kMinute;
  const bool over = all || ago > (matches.empty() || missing ? kKeepAsking : kDay);
  if (ids == had && !over) return Did::Later;

  json stats = {{"kills", kills}, {"deaths", deaths}, {"assists", assists}};
  if (!who.empty()) stats["champion"] = who;
  if (ids.size() == 1 && won + lost) stats["result"] = won ? "Win" : "Lose";
  if (ids.size() > 1) stats["matches"] = (int64_t)ids.size(), stats["matches won"] = won;
  const int before_s = before_s_, after_s = after_s_;
  const bool wrote = edit_session(dir / L"session.json", [&](Session& now) {
    now.extra["after"] = {{"service", "deadlock-api"}, {"account", account}, {"state", over ? "done" : "waiting"}, {"matches", ids}};
    if (ids.empty()) return;
    now.extra["stats"] = stats;
    now.extra["match_key"] = packs::pack_match_key("deadlock", "", shared);
    for (auto& m : marks) now.add_marker(m);
    auto made = build_highlights(now.markers, now.duration_ms(), before_s * 1000LL, after_s * 1000LL);
    // What the player did with one before stays with it.
    for (auto& old : now.highlights)
      for (auto& h : made)
        if (std::any_of(old.marker_ids.begin(), old.marker_ids.end(), [&](auto& id) { return std::find(h.marker_ids.begin(), h.marker_ids.end(), id) != h.marker_ids.end(); })) {
          h.kept = old.kept;
          if (!old.file.empty()) h.file = old.file, h.start_ms = old.start_ms, h.end_ms = old.end_ms;
          break;
        }
    now.highlights = std::move(made);
  });
  if (!wrote) return Did::Later;
  log_info("deadlock: {} match(es) in {}, {} moments{}", ids.size(), s.id, marks.size(), over ? "" : ", more may come");
  if (ids.empty()) return Did::Over;
  *said = std::format(L"{} kill{}, {} death{} in {}", kills, kills == 1 ? L"" : L"s", deaths, deaths == 1 ? L"" : L"s", ids.size() == 1 ? std::wstring(L"your match") : std::to_wstring(ids.size()) + L" matches");
  return Did::Wrote;
}

}  // namespace gl
