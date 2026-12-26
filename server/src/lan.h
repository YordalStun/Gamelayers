#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace gl::server {

// LAN Mode's ear: answers the crew's PCs that ask, on this network, where the server is.
// It only listens while LAN Mode is on.
class LanDoor {
 public:
  ~LanDoor() { stop(); }
  // `tag` is the crew's (see gl/invite.h); `port` is the one the server's HTTPS is on, and the UDP port with the same number is used here.
  void start(const std::string& tag, int port);
  void stop();
  bool running() const { return running_; }
  std::string problem() const;  // "" or why PCs can't find the server by themselves

 private:
  void run(std::string tag, int port);
  std::atomic<bool> running_{false};
  std::thread thread_;
  mutable std::mutex mu_;
  std::string problem_;
};

}  // namespace gl::server
