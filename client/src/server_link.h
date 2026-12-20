#pragma once
#include <string>

namespace gl {

// What the client knows about its friend server. Only the build check is
// wired up so far: login, presence and uploads come next.
struct ServerState {
  bool configured = false;
  std::string url;           // https://host:8443
  std::string username;
  int setup_build = 0;       // server build when the setup file was made
  bool reachable = false;
  int server_build = 0;
  bool mismatch = false;
  std::string error;
  std::string summary() const;  // one line for the Library header and About
};

ServerState load_server_state();
bool import_setup_file(const std::wstring& path, std::string* err);
// Calls GET /api/version with this PC's certificate and compares builds.
void refresh_server_state(ServerState& s);

}  // namespace gl
