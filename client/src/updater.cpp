#include "updater.h"
#include <chrono>
#include <format>
#include "gl/log.h"
#include "guard.h"

namespace gl {
using namespace std::chrono_literals;

std::string Updater::State::text() const {
  switch (what) {
    case Unknown: return "Not looked for a new version yet.";
    case Looking: return "Looking for a new version\u2026";
    case Newest: {
      const auto t = looked_ms ? local_stamp(looked_ms) : std::string();  // "2026-12-23_1320"
      return "You have the newest version." + (t.size() == 15 ? " Looked at " + t.substr(11, 2) + ":" + t.substr(13, 2) + "." : std::string());
    }
    case Getting: return std::format("Getting build {}\u2026 {}%", build, percent);
    case Ready: return std::format("Build {} is ready. It takes a few seconds.", build);
    case Failed: return why;
  }
  return {};
}

void Updater::start(HWND notify, bool by_itself) {
  notify_ = notify;
  by_itself_ = by_itself;
  if (auto u = update::waiting(update::my_build())) {
    ready_ = u;
    state_.what = State::Ready;
    state_.build = u->build;
  }
  worker_ = std::thread([this] { run(); });
}

void Updater::stop() {
  {
    std::lock_guard l(m_);
    stop_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) worker_.join();
}

void Updater::set_by_itself(bool on) {
  {
    std::lock_guard l(m_);
    if (by_itself_ == on) return;
    by_itself_ = on;
  }
  cv_.notify_all();
}

void Updater::look_now() {
  {
    std::lock_guard l(m_);
    asked_ = true;
  }
  cv_.notify_all();
}

Updater::State Updater::state() const { std::lock_guard l(m_); return state_; }
std::optional<UpdateInfo> Updater::ready() const { std::lock_guard l(m_); return ready_; }

void Updater::lost() {
  {
    std::lock_guard l(m_);
    ready_.reset();
    state_.what = State::Unknown;
    asked_ = true;
  }
  cv_.notify_all();
}

void Updater::set(const std::function<void(State&)>& change) {
  {
    std::lock_guard l(m_);
    change(state_);
  }
  PostMessageW(notify_, WM_UPDATE, 0, 0);
}

void Updater::run() {
  auto next = std::chrono::steady_clock::now() + (update::testing() ? 1s : 20s);  // let the PC finish starting first
  bool tidied = false;
  for (;;) {
    bool asked;
    {
      std::unique_lock l(m_);
      cv_.wait_for(l, 1s, [&] { return stop_ || asked_; });
      if (stop_) return;
      asked = std::exchange(asked_, false);
    }
    const auto now = std::chrono::steady_clock::now();
    if (!asked && (now < next || !by_itself_ || in_game_)) continue;
    if (!std::exchange(tidied, true)) guarded("tidying updates", [] { update::tidy(update::my_build()); });
    guarded("looking for updates", [&] { look(); });
    const bool failed = state().what == State::Failed;
    next = std::chrono::steady_clock::now() + (failed ? 30min : 240min);
  }
}

void Updater::look() {
  const auto had = ready();
  set([](State& s) { if (s.what != State::Ready) s.what = State::Looking; });
  std::string why;
  auto u = update::newest(&why);
  auto failed = [&](const std::string& w) {
    if (had) return;  // the one that's ready still is
    set([&](State& s) { s.what = State::Failed; s.why = w; });
  };
  if (!u) return failed(why);
  const int64_t when = unix_ms();
  if (u->build <= update::my_build()) {
    if (!had) set([&](State& s) { s.what = State::Newest; s.looked_ms = when; });
    return;
  }
  if (had && had->build >= u->build) return;
  log_info("update: build {} is out, this is build {}", u->build, update::my_build());
  set([&](State& s) { s = {State::Getting, u->build, 0, {}, when}; });
  int shown = 0;
  const auto got = update::fetch(*u, [&](uint64_t done, uint64_t total) {
    while (in_game_ && !stop_) Sleep(250);  // your game gets the whole connection; it carries on after
    const int p = total ? (int)(done * 100 / total) : 0;
    if (p != shown) {
      shown = p;
      set([&](State& s) { s.percent = p; });
    }
    return !stop_;
  }, &why);
  if (got == update::Got::Stopped) return;
  if (got == update::Got::Failed) {
    log_warn("update: {}", why);
    return failed(why);
  }
  {
    std::lock_guard l(m_);
    ready_ = u;
  }
  log_info("update: build {} is ready to install", u->build);
  set([&](State& s) { s = {State::Ready, u->build, 100, {}, when}; });
}

}  // namespace gl
