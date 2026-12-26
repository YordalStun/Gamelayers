#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gl {
struct Session;

// LAN Mode: how an app finds its crew's server on the network it's plugged into. The app asks
// everyone nearby "is the server of crew TAG here?" and the server answers just that app with its
// port. Nothing in it is secret or trusted: the app then connects over HTTPS and checks the
// server's certificate as always, so a wrong answer only costs a moment.
struct LanQuestion { std::string tag, nonce; };

std::string lan_question(const std::string& tag, const std::string& nonce);
std::optional<LanQuestion> read_lan_question(std::string_view packet);
std::string lan_answer(const LanQuestion& q, int port);
// The port, if this answers that question.
std::optional<int> read_lan_answer(std::string_view packet, const LanQuestion& q);

// "::ffff:192.168.1.5" -> "192.168.1.5": how a server that also speaks IPv6 sees an IPv4 neighbour.
std::string plain_ip(std::string_view ip);

// The IPv4 networks this PC is on right now, without the PC's own inner one (127.x).
struct LocalNet {
  std::string ip;         // this PC's address there
  std::string broadcast;  // reaches everyone on it; "" when that network has no such thing
};
std::vector<LocalNet> local_networks();

// Whether the app should open its Crew screen now and say "You are now in LAN Mode": once each time the
// owner switches it on (`since`, by the server's clock), as soon as the server is seen on this network.
// Not over a game or anything else that shouldn't be interrupted (`busy`): then right after it.
inline bool welcome_to_lan(int64_t told, bool here, int64_t since, bool busy) { return here && since > 0 && since != told && !busy; }

// How a PC reaches the server in LAN Mode, for the owner's page. Under this many Mbit/s something's wrong:
// an hour of play is about 11 GB, that would take a quarter of an hour or more to send.
constexpr int kLanSlowMbps = 100;
// What sending `bytes` in `ms` comes to, 0 if it was too quick to say.
int lan_mbps(int64_t bytes, double ms);

// Whether this match was recorded in LAN Mode and its original hasn't reached the server yet: then it
// must not be deleted or shrunk. After two weeks it's no longer waited for.
bool waits_for_lan(const Session& s, int64_t now_ms);

}  // namespace gl
