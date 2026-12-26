#include "gl/update.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <nlohmann/json.hpp>

namespace gl {
using nlohmann::json;

namespace {
constexpr uint64_t kMaxFile = 2ull << 30;  // GitHub's own limit for a file in a release
constexpr const char* kKinds[] = {"setup", "app", "media"};

bool plain_name(const std::string& s) {
  if (s.empty() || s.size() > 100 || s.front() == '.' || s.front() == '-' || s.back() == '.') return false;
  return std::all_of(s.begin(), s.end(), [](unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
  });
}

bool fingerprint(const std::string& s) {
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool ends_with(const std::string& s, const char* e) {
  const std::string t = e;
  return s.size() > t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}
}  // namespace

const UpdateFile* UpdateInfo::find(UpdateFile::Kind k) const {
  for (auto& f : files) if (f.kind == k) return &f;
  return nullptr;
}

const ServerPackage* UpdateInfo::server(const std::string& system) const {
  for (auto& s : servers) if (s.system == system) return &s;
  return nullptr;
}

uint64_t UpdateInfo::total_bytes() const {
  uint64_t n = 0;
  for (auto& f : files) n += f.size;
  return n;
}

std::optional<UpdateInfo> parse_update(const std::string& text, std::string* why) {
  auto no = [&](const char* w) -> std::optional<UpdateInfo> {
    if (why) *why = w;
    return std::nullopt;
  };
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return no("the update list can't be read");
  UpdateInfo u;
  try {
    u.build = j.at("build").get<int>();
    u.version = j.at("version").get<std::string>();
    u.notes = j.value("notes", std::string());
    for (auto& f : j.at("files")) {
      UpdateFile o;
      const auto kind = f.at("kind").get<std::string>();
      int k = -1;
      for (int i = 0; i < 3; ++i) if (kind == kKinds[i]) k = i;
      if (k < 0) continue;  // something a later version knows about
      o.kind = (UpdateFile::Kind)k;
      o.name = f.at("name").get<std::string>();
      o.tag = f.at("tag").get<std::string>();
      o.size = f.at("size").get<uint64_t>();
      o.sha256 = f.at("sha256").get<std::string>();
      if (!plain_name(o.name) || !plain_name(o.tag)) return no("the update list has a file name that isn't allowed");
      if (!o.size || o.size > kMaxFile) return no("the update list has a file size that can't be right");
      if (!fingerprint(o.sha256)) return no("the update list has a file without a fingerprint");
      if (o.kind != UpdateFile::Media && !ends_with(o.name, ".exe")) return no("the update list has the wrong kind of program");
      if (std::any_of(u.files.begin(), u.files.end(), [&](auto& e) {
            return e.name.size() == o.name.size() && std::equal(e.name.begin(), e.name.end(), o.name.begin(),
                                                                [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
          }))
        return no("the update list has the same file twice");
      u.files.push_back(std::move(o));
    }
  } catch (const json::exception&) {
    return no("the update list isn't complete");
  }
  // An odd server package is left out: it mustn't keep the app from updating.
  if (auto it = j.find("servers"); it != j.end() && it->is_array()) {
    for (auto& s : *it) {
      try {
        ServerPackage p{s.at("system").get<std::string>(), s.at("name").get<std::string>(), s.at("tag").get<std::string>(), s.at("size").get<uint64_t>(), s.at("sha256").get<std::string>()};
        if (plain_name(p.name) && plain_name(p.tag) && p.size && p.size <= kMaxFile && fingerprint(p.sha256) && !u.server(p.system)) u.servers.push_back(std::move(p));
      } catch (const json::exception&) {}
    }
  }
  if (u.build <= 0 || u.version.empty() || u.version.size() > 40) return no("the update list has no build number");
  if (!u.find(UpdateFile::Setup) || !u.find(UpdateFile::App)) return no("the update list has no program in it");
  return u;
}

std::string format_update(const UpdateInfo& u) {
  json files = json::array();
  for (auto& f : u.files)
    files.push_back({{"kind", kKinds[f.kind]}, {"name", f.name}, {"tag", f.tag}, {"size", f.size}, {"sha256", f.sha256}});
  json servers = json::array();
  for (auto& s : u.servers) servers.push_back({{"system", s.system}, {"name", s.name}, {"tag", s.tag}, {"size", s.size}, {"sha256", s.sha256}});
  return json{{"build", u.build}, {"version", u.version}, {"notes", u.notes}, {"files", files}, {"servers", servers}}.dump(2, ' ', false, json::error_handler_t::replace);
}

std::string download_text(uint64_t done, uint64_t total) {
  char b[64];
  const double mb = 1024.0 * 1024.0;
  if (total >= 1ull << 30) std::snprintf(b, sizeof b, "%.1f of %.1f GB", done / mb / 1024, total / mb / 1024);
  else if (total < 100 * 1024 * 1024) std::snprintf(b, sizeof b, "%.1f of %.1f MB", done / mb, total / mb);
  else std::snprintf(b, sizeof b, "%.0f of %.0f MB", done / mb, total / mb);
  return b;
}

InstallAttempt parse_attempt(const std::string& text) {
  InstallAttempt a;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return a;
  try {
    a.build = j.value("build", 0);
    a.tries = j.value("tries", 0);
    a.notes = j.value("notes", std::string());
  } catch (const json::exception&) {
    return {};
  }
  return a;
}

std::string format_attempt(const InstallAttempt& a) {
  return json{{"build", a.build}, {"tries", a.tries}, {"notes", a.notes}}.dump(2, ' ', false, json::error_handler_t::replace);
}

bool may_install_by_itself(const InstallAttempt& a, int build) { return a.build != build || a.tries < 2; }

}  // namespace gl
