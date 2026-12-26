#include "gl/invite.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>
#include "gl/util.h"

namespace gl {
namespace {
constexpr size_t kTagChars = 20;
constexpr const char* kB32 = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

bool alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
char upper(char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); }

bool valid_host(const std::string& h) {
  if (h.empty() || h.size() > 253) return false;
  if (h.find(':') != std::string::npos)  // IPv6
    return std::all_of(h.begin(), h.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) || c == ':' || c == '.' || c == '%'; });
  if (!alnum(h.front()) || !alnum(h.back())) return false;
  return std::all_of(h.begin(), h.end(), [](char c) { return alnum(c) || c == '-' || c == '.' || c == '_'; });
}
std::string without_scheme(std::string_view t) {
  std::string s = trim(std::string(t));
  const std::string low = to_lower(s);
  for (const char* pre : {"https://", "http://", "gamelayers://"})
    if (low.rfind(pre, 0) == 0) return s.substr(std::string(pre).size());
  return s;
}
std::string tidy_tag(std::string_view t) {
  std::string out;
  for (char c : t) {
    if (c == '-' || c == ' ') continue;
    c = upper(c);
    if (std::string_view(kB32).find(c) == std::string_view::npos) return {};
    out += c;
  }
  return out.size() == kTagChars ? out : std::string{};
}
size_t utf8_length(std::string_view s) {
  return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}
bool valid_utf8(std::string_view s) {
  for (size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!n || i + n > s.size()) return false;
    for (size_t k = 1; k < n; ++k)
      if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
    i += n;
  }
  return true;
}
}  // namespace

std::string format_address(const Address& a) {
  std::string h = a.host.find(':') != std::string::npos ? "[" + a.host + "]" : a.host;
  return a.port == kDefaultServerPort ? h : h + ":" + std::to_string(a.port);
}
std::string Invite::address() const { return format_address({host, port}); }
std::string Invite::url() const {
  return "https://" + (host.find(':') != std::string::npos ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

std::optional<Address> parse_address(std::string_view text) {
  std::string s = without_scheme(text);
  s = s.substr(0, s.find('/'));
  Address a;
  std::string port;
  if (!s.empty() && s[0] == '[') {
    auto close = s.find(']');
    if (close == std::string::npos) return std::nullopt;
    a.host = s.substr(1, close - 1);
    if (close + 1 < s.size()) {
      if (s[close + 1] != ':') return std::nullopt;
      port = s.substr(close + 2);
      if (port.empty()) return std::nullopt;
    }
  } else if (std::count(s.begin(), s.end(), ':') > 1) {
    a.host = s;  // a bare IPv6 address
  } else {
    auto colon = s.find(':');
    a.host = s.substr(0, colon);
    if (colon != std::string::npos) {
      port = s.substr(colon + 1);
      if (port.empty()) return std::nullopt;
    }
  }
  if (!port.empty()) {
    if (port.size() > 5 || !std::all_of(port.begin(), port.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    a.port = std::stoi(port);
    if (a.port < 1 || a.port > 65535) return std::nullopt;
  }
  if (!valid_host(a.host)) return std::nullopt;
  return a;
}

std::string tidy_code(std::string_view code) {
  std::string c;
  for (char ch : code) {
    if (ch == '-' || ch == ' ') continue;
    ch = upper(ch);
    if (std::string_view(kCodeAlphabet).find(ch) == std::string_view::npos) return {};
    c += ch;
  }
  if (c.size() != 10) return {};
  return c.substr(0, 4) + "-" + c.substr(4, 4) + "-" + c.substr(8, 2);
}

std::string authority_tag(const std::string& hex) {
  std::string out;
  int buf = 0, bits = 0;
  for (size_t i = 0; i + 1 < hex.size() && out.size() < kTagChars; i += 2) {
    buf = ((buf << 8) | std::stoi(hex.substr(i, 2), nullptr, 16)) & 0xffff;
    bits += 8;
    while (bits >= 5 && out.size() < kTagChars) {
      out += kB32[(buf >> (bits - 5)) & 31];
      bits -= 5;
    }
  }
  return out.size() == kTagChars ? out : std::string{};
}

std::string format_invite(const Invite& v) { return v.address() + "/" + v.code + "/" + v.tag; }

std::optional<Invite> parse_invite(std::string_view text, std::string* why) {
  auto fail = [&](const char* msg) {
    if (why) *why = msg;
    return std::nullopt;
  };
  std::vector<std::string> words;
  std::string cur;
  for (char c : text) {
    if (std::isspace(static_cast<unsigned char>(c)) || c == '"' || c == '<' || c == '>' || c == '`') {
      if (!cur.empty()) words.push_back(std::move(cur));
      cur.clear();
    } else cur += c;
  }
  if (!cur.empty()) words.push_back(cur);
  if (words.empty()) return fail("Paste the line your friend sent you.");
  bool half = false;
  for (auto& w : words) {
    std::string s = without_scheme(w);
    while (!s.empty() && (s.back() == '.' || s.back() == ',' || s.back() == '/' || s.back() == ')')) s.pop_back();
    auto a = s.find('/');
    if (a == std::string::npos) continue;
    auto b = s.find('/', a + 1);
    auto addr = parse_address(s.substr(0, a));
    const std::string code = tidy_code(s.substr(a + 1, b == std::string::npos ? b : b - a - 1));
    if (!addr || code.empty()) continue;
    const std::string tag = b == std::string::npos ? std::string{} : tidy_tag(s.substr(b + 1));
    if (tag.empty()) { half = true; continue; }
    return Invite{addr->host, addr->port, code, tag};
  }
  if (half) return fail("The end of that line is missing. Copy the whole line your friend sent you.");
  return fail("That doesn't look like an invite. It's one line, like friends.example.net/K7QF-9TMB-X4/ABCD\u2026");
}

bool is_private_host(const std::string& h) {
  const std::string l = to_lower(h);
  if (l == "localhost" || l == "::1" || l.ends_with(".local") || l.ends_with(".lan") || l.ends_with(".home")) return true;
  if (l.rfind("fe80:", 0) == 0 || l.rfind("fc", 0) == 0 || l.rfind("fd", 0) == 0) return l.find(':') != std::string::npos;
  int a = 0, b = 0, c = 0, d = 0;
  char tail = 0;
  if (std::sscanf(l.c_str(), "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) == 4)
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 169 && b == 254);
  return l.find('.') == std::string::npos && l.find(':') == std::string::npos;  // a bare PC name
}

std::string tidy_display_name(std::string_view name, std::string* why) {
  auto fail = [&](const char* msg) {
    if (why) *why = msg;
    return std::string{};
  };
  if (!valid_utf8(name)) return fail("That name has characters that can't be used.");
  std::string out;
  for (size_t i = 0; i < name.size(); ++i) {
    char c = name[i];
    // Invisible and direction-changing characters (U+200B-F, U+202A-E, U+2066-9) can make one name look like another.
    if (c == '\xE2' && i + 2 < name.size()) {
      const auto b = static_cast<unsigned char>(name[i + 1]), d = static_cast<unsigned char>(name[i + 2]);
      if ((b == 0x80 && ((d >= 0x8B && d <= 0x8F) || (d >= 0xAA && d <= 0xAE))) || (b == 0x81 && d >= 0xA6 && d <= 0xA9)) {
        i += 2;
        continue;
      }
    }
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
    out += c;
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  if (out.empty()) return fail("Type the name your crew should see.");
  if (utf8_length(out) > 24) return fail("Keep the name to 24 characters.");
  return out;
}

bool valid_username(std::string_view u) {
  if (u.size() < 2 || u.size() > 32) return false;
  return std::all_of(u.begin(), u.end(), [](char c) { return alnum(c) || c == '_' || c == '-' || c == '.'; });
}

}  // namespace gl
