#pragma once
#include <optional>
#include <string>
#include <vector>

namespace gl {

// Where the crew's server is on the network this PC is plugged into, once it's been found there
// (LAN Mode, see gl/lan.h). While it's set every call goes straight to it, instead of out to the
// internet and back in. SyncWorker's heart finds it, and forgets it when it stops answering.
struct LanRoute {
  std::string host;
  int port = 0;
  bool operator==(const LanRoute&) const = default;
};
std::optional<LanRoute> lan_route();
void set_lan_route(std::optional<LanRoute> r);

// Asks on every network this PC is on where the server of crew `tag` is. Returns as soon as there's
// an answer, at the latest after `wait_ms`. Anyone can answer: check the certificate before using it.
std::vector<LanRoute> ask_lan(const std::string& tag, const std::vector<int>& ports, int wait_ms = 900);

// How this PC reaches that address: "cable", "wifi", "same" (the server runs on this very PC) or "" if Windows won't say.
std::string lan_over(const std::string& host);

}  // namespace gl
