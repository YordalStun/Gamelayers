#pragma once
#include <functional>
#include <string>
#include "gl/util.h"

namespace gl {

// What the client knows about its Crew Clips server.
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

// Signed-in API access with this PC's certificate. The password is kept
// encrypted to this Windows account (DPAPI) so sessions renew on their own.
class ServerApi {
 public:
  ~ServerApi();
  bool open(std::string* err);           // certificate, address, saved sign-in
  bool has_credentials() const { return !password_.empty(); }
  const std::string& username() const { return user_; }
  // Signs in; on success the password is saved. `must_change` is set when
  // the server wants a new password before anything else.
  bool login(const std::string& user, const std::string& password, bool* must_change, std::string* err);
  bool change_password(const std::string& old_pw, const std::string& new_pw, std::string* err);
  void forget_credentials();
  // A JSON call (or binary with content_type). Signs in again once on 401.
  struct Reply { int status = 0; std::string body; std::string error; };
  Reply call(const std::string& method, const std::string& path, const std::string& body = {},
             const std::string& content_type = "application/json", int timeout_ms = 15000);
  // GET a large file to disk, resuming a partial file. progress(done, total).
  bool download(const std::string& path, const fs::path& file, const std::function<bool()>& cancel,
                const std::function<void(uint64_t, uint64_t)>& progress, std::string* err);

 private:
  Reply raw(const std::string& method, const std::string& path, const std::string& body, const std::string& ct,
            int timeout_ms);
  void* store_ = nullptr;       // HCERTSTORE
  const void* cert_ = nullptr;  // PCCERT_CONTEXT
  std::wstring host_;
  int port_ = 443;
  std::string ca_pem_, user_, password_, token_, machine_id_;
};

// The server's error message from a reply, or a plain description.
std::string reply_error(const ServerApi::Reply& r);

}  // namespace gl
