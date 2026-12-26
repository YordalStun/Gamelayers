#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace gl::server {

// Who may connect, decided before any work is done for them. Somebody who has signed in is always welcome, and so is
// this server's own network. An address nobody signed in from may knock now and then; one that keeps hammering is
// blocked: 15 minutes, then an hour, then a day. All in memory: starting the server again forgives everybody.
class Gate {
 public:
  static constexpr int kKnocks = 60;        // from one address in a minute
  static constexpr int kAtOnce = 8;         // open at the same time, for one address
  static constexpr int kStrangers = 16;     // and for all of them together: half the server stays free for the crew
  explicit Gate(bool local_too = false) : local_too_(local_too) {}  // tests only have their own network
  int64_t enter(const std::string& ip, int64_t now_ms);  // a ticket, 0: hang up
  void leave(int64_t ticket);
  void known(const std::string& ip, int64_t now_ms);     // somebody signed in from there: fine for a day
  std::vector<std::string> new_blocks();                 // since the last time this was asked
  int blocked(int64_t now_ms) const;                     // how many are blocked now
  int64_t turned_away() const;                           // connections refused since the start
  static std::string address(std::string ip);            // one IPv6 home is one address

 private:
  struct One {
    double knocks = 0;
    int64_t at = 0, known_until = 0, blocked_until = 0;
    int open = 0, strikes = 0;
  };
  void forget(int64_t now_ms);
  const bool local_too_;
  mutable std::mutex mu_;
  std::map<std::string, One> all_;
  struct Ticket { std::string ip; bool stranger; };
  std::map<int64_t, Ticket> inside_;
  std::vector<std::string> fresh_;
  int64_t next_ = 1, refused_ = 0;
  int strangers_ = 0;
};

}  // namespace gl::server
