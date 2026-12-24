#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace gl {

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

}  // namespace gl
