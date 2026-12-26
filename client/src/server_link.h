#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "gl/invite.h"
#include "gl/util.h"
#include "lan.h"

namespace gl {

std::string sha256_hex(const std::string& data);  // small letters

// What the client knows about its Crew Clips server.
struct ServerState {
  bool configured = false;
  std::string url;           // https://host:8443
  std::string username;
  int setup_build = 0;       // server build when this PC joined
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
// Forget the server altogether: address, certificate and password. Recordings stay.
void leave_server();

// The certificate this PC identifies itself with, opened once and shared by every call.
struct DeviceCert;

// Signed-in API access with this PC's certificate. The password is kept
// encrypted to this Windows account (DPAPI) so sessions renew on their own,
// and every ServerApi in the app shares one session.
class ServerApi {
 public:
  bool open(std::string* err);           // certificate, address (this network's, if the server's been found on it), saved sign-in
  void go_to(const LanRoute& r);         // this one address instead, from now on
  std::string crew_tag() const;          // the crew's, from its certificate authority: see gl/lan.h
  int port() const { return port_; }
  bool nearby() const;                   // the server is on this network
  std::string host() const;              // where it's being reached, without the port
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
             const std::string& content_type = "application/json", int timeout_ms = 15000,
             const std::function<bool(size_t)>& on_sent = {});
  // GET a large file of `bytes` to disk, resuming a partial one. progress(done, total).
  bool download(const std::string& path, int64_t bytes, const fs::path& file, const std::function<bool()>& cancel,
                const std::function<void(uint64_t, uint64_t)>& progress, std::string* err);

 private:
  Reply raw(const std::string& method, const std::string& path, const std::string& body, const std::string& ct,
            int timeout_ms, const std::function<bool(size_t)>& on_sent = {});
  std::string token() const;
  std::shared_ptr<DeviceCert> cert_;
  std::wstring host_;
  int port_ = 443;
  std::string ca_pem_, user_, password_, machine_id_;
};

// The server's error message from a reply, or a plain description.
std::string reply_error(const ServerApi::Reply& r);

// Joining with the one-line invite. Nothing about you is sent until the
// server has shown it's the one the invite was made by.
struct JoinInfo {
  std::string kind;      // crew: join as someone new | setup: be the owner | device: another PC of yours
  std::string crew;      // its name ("" when a new server has none yet)
  std::vector<std::string> members;
  int seats_left = 0;
  std::string username, name;  // device: whose PC this will be
  int server_build = 0;
};
struct JoinForm { std::string username, display_name, password, crew_name; };
class JoinDoor {
 public:
  explicit JoinDoor(Invite v) : inv_(std::move(v)) {}
  bool lookup(JoinInfo* out, std::string* err);
  // On success this PC is part of the crew and signed in. `why` is the server's
  // short reason ("username_taken", ...), to point at the right box.
  bool join(const JoinForm& f, std::string* why, std::string* err);

 private:
  bool knock(std::string* err);
  ServerApi::Reply send(const std::string& method, const std::string& path, const std::string& body);
  Invite inv_;
  std::optional<LanRoute> near_;  // it was found on this network instead
  std::string ca_pem_;
};

}  // namespace gl
