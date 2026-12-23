#include "crew_hub.h"
#include <algorithm>
#include <format>
#include "gl/background.h"
#include "gl/json_safe.h"
#include "gl/log.h"
#include "guard.h"
#include "server_link.h"

namespace gl {
using nlohmann::json;

// ---------------------------------------------------------------- transfers

void TransferBoard::put(Transfer t) {
  std::lock_guard lk(mu_);
  t.changed_ms = steady_ms();
  Row& r = rows_[t.key];
  r.t = std::move(t);
  r.mark_ms = 0;
  ++version_;
}

void TransferBoard::state(const std::string& key, Transfer::State s, const std::string& note) {
  std::lock_guard lk(mu_);
  auto it = rows_.find(key);
  if (it == rows_.end()) return;
  auto& t = it->second.t;
  if (t.state == s && t.note == note) return;
  if (t.state != s) it->second.mark_ms = 0, t.rate = 0;
  t.state = s;
  t.note = note;
  t.changed_ms = steady_ms();
  ++version_;
}

void TransferBoard::progress(const std::string& key, int64_t done, int64_t total) {
  std::lock_guard lk(mu_);
  auto it = rows_.find(key);
  if (it == rows_.end()) return;
  auto& [t, mark_ms, mark_done] = it->second;
  const int64_t now = steady_ms();
  t.done = done;
  t.total = total;
  if (!mark_ms) mark_ms = now, mark_done = done;
  else if (now - mark_ms >= 700) {
    const double r = (double)std::max<int64_t>(0, done - mark_done) * 1000 / (double)(now - mark_ms);
    t.rate = t.rate > 0 ? t.rate * 0.6 + r * 0.4 : r;
    mark_ms = now;
    mark_done = done;
  }
  ++version_;
}

void TransferBoard::remove(const std::string& key) {
  std::lock_guard lk(mu_);
  if (rows_.erase(key)) ++version_;
}

void TransferBoard::clear_finished() {
  std::lock_guard lk(mu_);
  std::erase_if(rows_, [](auto& r) { return r.second.t.state == Transfer::Done || r.second.t.state == Transfer::Failed; });
  ++version_;
}

std::vector<Transfer> TransferBoard::list() const {
  std::vector<Transfer> out;
  {
    std::lock_guard lk(mu_);
    for (auto& [k, r] : rows_) out.push_back(r.t);
  }
  auto rank = [](const Transfer& t) {
    switch (t.state) {
      case Transfer::Running: return 0;
      case Transfer::Preparing: return 1;
      case Transfer::Paused: return 2;
      case Transfer::Waiting: return 3;
      default: return 4;
    }
  };
  std::stable_sort(out.begin(), out.end(), [&](auto& a, auto& b) {
    if (rank(a) != rank(b)) return rank(a) < rank(b);
    return rank(a) == 4 ? a.changed_ms > b.changed_ms : a.key < b.key;
  });
  return out;
}

std::optional<Transfer> TransferBoard::find(const std::string& key) const {
  std::lock_guard lk(mu_);
  auto it = rows_.find(key);
  return it == rows_.end() ? std::nullopt : std::optional(it->second.t);
}

void TransferBoard::cancel(const std::string& key) {
  std::lock_guard lk(mu_);
  cancelled_.insert(key);
}
bool TransferBoard::cancelled(const std::string& key) const {
  std::lock_guard lk(mu_);
  return cancelled_.count(key) > 0;
}
void TransferBoard::forget_cancel(const std::string& key) {
  std::lock_guard lk(mu_);
  cancelled_.erase(key);
}

int TransferBoard::active() const {
  std::lock_guard lk(mu_);
  return (int)std::count_if(rows_.begin(), rows_.end(), [](auto& r) { return r.second.t.state < Transfer::Done; });
}

// ---------------------------------------------------------------- hub

namespace {
constexpr UINT WM_HUB_RUN = WM_APP + 1;  // lParam: std::function<void()>*
}

void CrewHub::start(HINSTANCE inst) {
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesCrewHub";
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(0, L"LobbyTapesCrewHub", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr);
  th_ = std::thread([this] { guarded("downloads", [this] { downloader(); }); });
}

void CrewHub::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
  if (hwnd_) DestroyWindow(hwnd_);
  hwnd_ = nullptr;
}

LRESULT CALLBACK CrewHub::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_HUB_RUN) {
    std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(lp));
    guarded("crew result", [&] { (*f)(); });
    return 0;
  }
  return DefWindowProcW(h, m, wp, lp);
}

void CrewHub::post(std::function<void()> f) {
  auto* p = new std::function<void()>(std::move(f));
  if (!PostMessageW(hwnd_, WM_HUB_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

void CrewHub::run(std::function<Answer()> work, std::function<void(const Answer&)> then) {
  if (demo_) return;
  background([this, work = std::move(work), then = std::move(then)] {
    auto a = std::make_shared<Answer>(guarded("crew call", work, Answer{false, "something went wrong", {}}));
    if (then) post([then, a] { then(*a); });
  });
}

void CrewHub::call(const std::string& method, const std::string& path, json body, std::function<void(const Answer&)> then) {
  if (demo_) {
    auto it = pages_.find(path);
    if (method == "GET" && then && it != pages_.end()) then({true, {}, it->second});
    return;
  }
  run([method, path, body = std::move(body)] {
    ServerApi api;
    Answer a;
    if (!api.open(&a.error)) return a;
    auto r = api.call(method, path, body.is_null() ? std::string() : body.dump(-1, ' ', false, json::error_handler_t::replace));
    a.ok = r.status >= 200 && r.status < 300;
    a.body = parse_object(r.body);
    if (!a.ok) a.error = reply_error(r);
    return a;
  }, std::move(then));
}

void CrewHub::set_demo(CrewData d, std::map<std::string, json> pages) {
  demo_ = true;
  loaded_ = true;
  pages_ = std::move(pages);
  data_ = std::move(d);
  for (auto& f : listeners_) f();
}

void CrewHub::refresh() {
  if (demo_ || !hwnd_) return;
  if (refreshing_) { again_ = true; return; }  // one at a time; what changed meanwhile comes with the next
  refreshing_ = true;
  background([this] {
    auto d = std::make_shared<CrewData>(guarded("crew fetch", [] { return fetch_crew(); }, CrewData{}));
    post([this, d] {
      refreshing_ = false;
      take(std::move(*d));
      if (std::exchange(again_, false)) refresh();
    });
  });
}

void CrewHub::take(CrewData d) {
  const bool first = !loaded_ || data_.me != d.me;
  loaded_ = true;
  if (!d.ok && d.configured && d.signed_in && !d.must_change_password && data_.me == d.me && !data_.members.empty()) {
    // Out of reach for a moment: keep showing what we knew, with nobody online.
    CrewData keep = data_;
    keep.ok = false;
    keep.error = d.error;
    for (auto& m : keep.members) if (m.state != "offline") m.state = "offline", m.last_seen_utc.clear();
    data_ = std::move(keep);
  } else {
    data_ = std::move(d);
  }
  // Tell you once about each new thing. Not while you're playing: it waits.
  if (data_.ok && !in_game_ && on_notify) {
    std::vector<const CrewRequest*> asked;
    for (auto& r : data_.requests) {
      if (r.needs_me() && told_asked_.insert(r.id).second) asked.push_back(&r);
      if (r.mine && r.status == "approved" && told_ready_.insert(r.id).second && !first)
        on_notify(widen(r.owner_name) + L" sent you a clip", L"It's ready on the Crew page, under Clips.");
    }
    if (asked.size() == 1)
      on_notify(widen(asked[0]->requester_name) + L" asks for a clip", asked[0]->note.empty() ? L"Say yes or no on the Crew page, under Clips." : L"\u201c" + widen(asked[0]->note) + L"\u201d");
    else if (!asked.empty())
      on_notify(std::format(L"{} clip requests for you", asked.size()), L"Say yes or no on the Crew page, under Clips.");
  }
  for (auto& f : listeners_) f();
}

// ---------------------------------------------------------------- downloads

void CrewHub::download(const CrewVideo& v, std::function<void()> then, bool first) {
  if (demo_) return;
  {
    std::lock_guard lk(mu_);
    if (now_ == v.id) {
      if (then) now_then_.push_back(std::move(then));
      return;
    }
    auto it = std::find_if(queue_.begin(), queue_.end(), [&](auto& w) { return w.v.id == v.id; });
    Want w = it != queue_.end() ? std::move(*it) : Want{v, {}};
    if (it != queue_.end()) queue_.erase(it);
    if (then) w.then.push_back(std::move(then));
    if (first) queue_.push_front(std::move(w));
    else queue_.push_back(std::move(w));
  }
  Transfer t;
  t.key = v.id;
  t.title = !v.title.empty() ? v.title : !v.game.empty() ? v.game : "A game";
  t.with = v.owner_name;
  t.total = v.bytes;
  board_.forget_cancel(v.id);
  board_.put(t);
  cv_.notify_all();
}

void CrewHub::cancel(const std::string& key) {
  bool waiting = false;
  {
    std::lock_guard lk(mu_);
    waiting = std::erase_if(queue_, [&](auto& w) { return w.v.id == key; }) > 0;
  }
  if (waiting) { board_.remove(key); return; }
  board_.cancel(key);  // whoever is sending or fetching it stops and tidies up
  cv_.notify_all();
  if (on_wake_sync) on_wake_sync();
}

void CrewHub::share(OutboxItem item) {
  if (demo_) return;
  Transfer t;
  t.key = item.key;
  t.up = true;
  t.title = item.title.empty() ? item.game : item.title;
  board_.forget_cancel(item.key);
  board_.put(t);
  add_to_outbox(std::move(item));
  if (on_wake_sync) on_wake_sync();
}

void CrewHub::set_in_game(bool on) {
  if (in_game_.exchange(on) != on) cv_.notify_all();
}

void CrewHub::downloader() {
  for (;;) {
    CrewVideo v;
    {
      std::unique_lock lk(mu_);
      cv_.wait(lk, [this] { return stop_ || (!queue_.empty() && !in_game_); });
      if (stop_) return;
      v = queue_.front().v;
      now_ = v.id;
      now_then_ = std::move(queue_.front().then);
      queue_.pop_front();
    }
    board_.state(v.id, Transfer::Running);
    std::string err;
    int tries = 0;
    bool ok = false;
    for (;;) {
      err.clear();
      const int64_t t0 = steady_ms();
      ok = guarded("download", [&] {
        return download_crew_video(v, [&] { return stop_ || in_game_ || board_.cancelled(v.id); },
                                   [&](uint64_t done, uint64_t total) { board_.progress(v.id, (int64_t)done, (int64_t)total); }, &err);
      }, false);
      if (ok || stop_ || in_game_ || board_.cancelled(v.id)) break;
      if (err.find("no longer on the server") != std::string::npos || err.find("enough space") != std::string::npos || err.find("has changed") != std::string::npos) break;
      if (steady_ms() - t0 > 60'000) tries = 0;  // it was getting somewhere
      if (++tries > 5) break;
      board_.state(v.id, Transfer::Paused, "The connection dropped. Trying again\u2026");
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, std::chrono::seconds(5 * tries), [&] { return stop_ || in_game_.load(); });
      if (stop_) return;
      board_.state(v.id, Transfer::Running);
    }
    std::vector<std::function<void()>> then;
    {
      std::lock_guard lk(mu_);
      then = std::move(now_then_);
      now_then_.clear();
      now_.clear();
      if (!ok && in_game_ && !stop_ && !board_.cancelled(v.id)) {
        queue_.push_front({v, std::move(then)});  // carries on from here after the game
        board_.state(v.id, Transfer::Paused, "Paused while you play");
        continue;
      }
    }
    if (stop_) return;
    if (ok) {
      board_.progress(v.id, v.bytes, v.bytes);
      board_.state(v.id, Transfer::Done);
      log_info("downloaded video {}", v.id);
    } else if (board_.cancelled(v.id)) {
      std::error_code ec;
      fs::remove(fs::path(crew_cache_file(v.id).wstring() + L"." + std::to_wstring(v.bytes) + L".part"), ec);
      board_.remove(v.id);
      board_.forget_cancel(v.id);
    } else {
      board_.state(v.id, Transfer::Failed, err);
      log_warn("download of {} failed: {}", v.id, err);
    }
    post([this, ok, then] {
      if (ok) for (auto& f : then) f();
      refresh();
    });
  }
}

}  // namespace gl
