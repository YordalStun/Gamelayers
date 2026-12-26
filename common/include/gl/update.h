#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gl {

// Our project on GitHub, where releases are. It was called Gamelayers first, and GitHub may know either name.
inline constexpr const char* kUpdateRepo = "/YordalStun/Lobby-Tapes";
inline constexpr const char* kUpdateRepoOld = "/YordalStun/Gamelayers";

// What a release on GitHub holds, read from its update.json (made by tools/make-update.py).
// Setup, App: the small setup that shows the splash, and the installer it runs.
// Media: pictures and videos the app shows, kept in the app's own folder.
struct UpdateFile {
  enum Kind { Setup, App, Media } kind = Media;
  std::string name;    // a plain file name
  std::string tag;     // the release it is in: big videos stay in one, so an update doesn't bring them again
  uint64_t size = 0;
  std::string sha256;  // lower-case hex
};

// The crew server of the same release, packed for one system. Kept apart from the files above, because
// the app gets all of those.
struct ServerPackage {
  std::string system;  // "win64" or "linux-x64"
  std::string name, tag;
  uint64_t size = 0;
  std::string sha256;
};

struct UpdateInfo {
  int build = 0;
  std::string version;  // "0.1.0"
  std::string notes;    // what's new, a few plain lines
  std::vector<UpdateFile> files;
  std::vector<ServerPackage> servers;  // empty in releases from before the server updated itself

  const ServerPackage* server(const std::string& system) const;
  const UpdateFile* find(UpdateFile::Kind k) const;
  uint64_t total_bytes() const;
};

// Nothing in it is trusted: names can't leave their folder, and every file needs a size and a fingerprint.
std::optional<UpdateInfo> parse_update(const std::string& json, std::string* why = nullptr);
std::string format_update(const UpdateInfo& u);

// "Getting Lobby Tapes · 4.2 of 9.6 MB"
std::string download_text(uint64_t done, uint64_t total);

// Remembers an install that was started, so one that keeps failing isn't tried again for ever.
struct InstallAttempt {
  int build = 0;
  int tries = 0;
  std::string notes;
};
InstallAttempt parse_attempt(const std::string& json);
std::string format_attempt(const InstallAttempt& a);
// May this build be installed without being asked again?
bool may_install_by_itself(const InstallAttempt& a, int build);

}  // namespace gl
