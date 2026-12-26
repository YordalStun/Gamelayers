#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace gl {

// The one line a crew owner sends a friend (and the line a new server prints
// for its owner): where the server is, the code that lets them in, and the
// fingerprint of the server's own certificate authority so the app knows it is
// talking to the right server before it sends anything.
//
//   friends.example.net/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV
//   192.168.1.20:9000/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV
struct Invite {
  std::string host;  // name, IPv4, or IPv6 without the brackets
  int port = 8443;
  std::string code;  // "K7QF-9TMB-X4"
  std::string tag;   // 20 characters from the certificate authority's SHA-256
  std::string address() const;  // host[:port]
  std::string url() const;      // https://host:port
};

constexpr int kDefaultServerPort = 8443;
constexpr const char* kCodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // no 0/O/1/I

std::string format_invite(const Invite& v);
// Finds the invite inside whatever was pasted (a whole chat message is fine).
// On failure `why` is a sentence for the person who pasted it.
std::optional<Invite> parse_invite(std::string_view text, std::string* why = nullptr);

// "k7qf 9tmb-x4" -> "K7QF-9TMB-X4"; empty when it can't be a code.
std::string tidy_code(std::string_view code);
// First 100 bits of a SHA-256 (given as hex) as 20 base32 characters.
std::string authority_tag(const std::string& sha256_hex);

struct Address { std::string host; int port = kDefaultServerPort; };
std::optional<Address> parse_address(std::string_view text);  // "host", "host:port", "[v6]:port", with or without https://
std::string format_address(const Address& a);
// An address only reachable from inside the same home or PC (192.168.x.x, 10.x, localhost...).
bool is_private_host(const std::string& host);

// The name the crew sees: trimmed, 1-24 characters, no control characters.
// Empty result = not usable; `why` says so in words.
std::string tidy_display_name(std::string_view name, std::string* why = nullptr);
// The name you sign in with: 2-32 letters, digits, '.', '-', '_'.
bool valid_username(std::string_view u);

}  // namespace gl
