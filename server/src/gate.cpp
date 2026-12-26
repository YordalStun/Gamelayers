#include "gate.h"
#include <algorithm>
#include <utility>
#include "gl/invite.h"

namespace gl::server {
namespace {
constexpr int64_t kMinute = 60'000, kDay = 24 * 60 * kMinute;

bool local(const std::string& ip) {
  if (ip.empty() || ip.starts_with("fe8") || ip.starts_with("fe9") || ip.starts_with("fea") || ip.starts_with("feb") || ip.starts_with("fc") || ip.starts_with("fd")) return true;
  return ip == "::1" || is_private_host(ip);
}
}  // namespace

std::string Gate::address(std::string ip) {
  if (const auto p = ip.find('%'); p != std::string::npos) ip.resize(p);
  if (ip.starts_with("::ffff:") && ip.find('.') != std::string::npos) return ip.substr(7);
  if (ip.find(':') == std::string::npos || ip == "::1") return ip;
  // IPv6: a home has the first four groups, and can use as many addresses behind them as it likes.
  std::vector<std::string> groups(1);
  const auto gap = ip.find("::");
  for (char c : ip.substr(0, gap)) if (c == ':') groups.emplace_back(); else groups.back() += c;
  if (groups.back().empty()) groups.pop_back();
  groups.resize(std::max<size_t>(groups.size(), 4), "0");
  return groups[0] + ":" + groups[1] + ":" + groups[2] + ":" + groups[3] + "::/64";
}

int64_t Gate::enter(const std::string& from, int64_t now) {
  const std::string ip = address(from);
  std::lock_guard lk(mu_);
  if (!local_too_ && local(ip)) {
    inside_[next_] = {"", false};
    return next_++;
  }
  if (all_.size() > 20'000) forget(now);
  One& o = all_[ip];
  const bool stranger = o.known_until <= now;
  if (stranger) {
    if (o.blocked_until > now) { ++refused_; return 0; }
    o.knocks = std::max(0.0, o.knocks - (double)(now - o.at) * kKnocks / kMinute) + 1;
    if (now - o.at > 7 * kDay) o.strikes = 0;
    o.at = now;
    if (o.knocks > kKnocks) {
      static constexpr int64_t kFor[] = {15 * kMinute, 60 * kMinute, kDay};
      o.blocked_until = now + kFor[std::min(o.strikes++, 2)];
      o.knocks = 0;
      if (fresh_.size() < 1000) fresh_.push_back(ip);
      ++refused_;
      return 0;
    }
    if (o.open >= kAtOnce || strangers_ >= kStrangers) { ++refused_; return 0; }
    ++strangers_;
  }
  ++o.open;
  inside_[next_] = {ip, stranger};
  return next_++;
}

void Gate::leave(int64_t ticket) {
  std::lock_guard lk(mu_);
  const auto it = inside_.find(ticket);
  if (it == inside_.end()) return;
  if (it->second.stranger) --strangers_;
  if (const auto o = all_.find(it->second.ip); o != all_.end()) --o->second.open;
  inside_.erase(it);
}

void Gate::known(const std::string& from, int64_t now) {
  const std::string ip = address(from);
  std::lock_guard lk(mu_);
  if (!local_too_ && local(ip)) return;
  One& o = all_[ip];
  o.known_until = now + kDay;
  o.at = now;
  o.knocks = 0;
  // The connections it has already don't take up a stranger's place any longer.
  for (auto& [n, t] : inside_)
    if (t.stranger && t.ip == ip) t.stranger = false, --strangers_;
}

void Gate::forget(int64_t now) {
  std::erase_if(all_, [&](const auto& x) {
    const One& o = x.second;
    return !o.open && o.known_until <= now && o.blocked_until <= now && (o.strikes == 0 ? now - o.at > kMinute : now - o.at > 7 * kDay);
  });
}

std::vector<std::string> Gate::new_blocks() { std::lock_guard lk(mu_); return std::exchange(fresh_, {}); }
int Gate::blocked(int64_t now) const {
  std::lock_guard lk(mu_);
  return (int)std::count_if(all_.begin(), all_.end(), [&](const auto& x) { return x.second.blocked_until > now && x.second.known_until <= now; });
}
int64_t Gate::turned_away() const { std::lock_guard lk(mu_); return refused_; }

}  // namespace gl::server
