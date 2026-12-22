#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "crypto.h"
#include "gl/util.h"

namespace httplib { class SSLServer; struct Request; struct Response; }

namespace gl::server {

constexpr int64_t GB = 1024LL * 1024 * 1024;

// Sized for the decided target: one group of 5 friends on a 100 GB VPS.
struct Options {
  fs::path data_dir;
  std::string bind = "::";  // dual stack; "0.0.0.0" for IPv4 only
  int port = 8443;                         // 0 = pick a free port (tests)
  int pbkdf2_iterations = 210000;
  int64_t media_cap_bytes = 55 * GB;
  int64_t full_reserve_bytes = 10 * GB;    // full-quality requests
  int64_t multicam_share_bytes = 45 * GB;  // sum of all weekly caps may not exceed this
  int64_t default_weekly_cap = 9 * GB;
  int retention_days = 7;
  int64_t max_chunk_bytes = 16LL * 1024 * 1024;
  int session_hours = 24;
  int admin_session_hours = 12;
};

struct InitResult {
  fs::path admin_setup_file;
  std::string server_url;
};

struct NewUser {
  std::string username;
  std::string temp_password;
  std::string setup_json;           // contents of <username>.gl-cert
  crypto::KeyCert device;           // also returned for tests and tooling
  std::string fingerprint;
};

struct AdminPairing {
  std::string totp_secret_b32;
  std::string totp_uri;
  std::vector<std::string> recovery_codes;
  std::string admin_fingerprint;
};

class FriendServer {
 public:
  explicit FriendServer(Options o);
  ~FriendServer();

  // First-time setup: certificate authority, server certificate, admin key file.
  static std::optional<InitResult> init(const fs::path& data_dir, const std::vector<std::string>& hosts,
                                        int port, std::string* err);
  bool open(std::string* err);  // load database and certificates

  // Admin operations (console and admin API share these).
  std::optional<std::string> create_group(const std::string& name, std::string* err);  // -> invite code
  std::optional<NewUser> add_user(const std::string& username, const std::string& group, const std::string& role,
                                  int64_t weekly_cap_bytes, std::string* err);
  std::optional<NewUser> issue_device(const std::string& username, std::string* err);
  std::optional<std::string> reset_password(const std::string& username, std::string* err);
  bool set_weekly_cap(const std::string& username, int64_t bytes, std::string* err);
  bool revoke_device(const std::string& fingerprint, std::string* err);
  std::optional<AdminPairing> accept_admin(std::string* err);  // console only
  std::optional<std::string> pending_admin();
  nlohmann::json status();
  nlohmann::json list_users();
  void maintenance();  // retention, caps, expired tokens

  // HTTPS
  bool start(std::string* err);  // listens on a background thread
  void stop();
  int port() const { return port_; }

  const Options& options() const { return opt_; }
  fs::path ca_path() const { return opt_.data_dir / "ca.pem"; }

 private:
  struct Caller;
  void routes();
  std::optional<Caller> auth(const httplib::Request& req, httplib::Response& res, bool admin);
  std::string peer_fingerprint(const httplib::Request& req);
  std::string peer_role(const httplib::Request& req);
  int64_t stored_bytes(const std::string& where_sql, const std::vector<std::string>& args = {});
  void delete_upload(const std::string& id, const std::string& why);
  void audit(const std::string& who, const std::string& what);
  bool locked_out(const std::string& source);
  void note_failure(const std::string& source);
  void clear_failures(const std::string& source);
  fs::path media_path(const std::string& upload_id) const;

  Options opt_;
  struct Impl;
  std::unique_ptr<Impl> impl_;
  int port_ = 0;
  std::thread thread_;
  std::thread maint_;
  std::atomic<bool> running_{false};
};

}  // namespace gl::server
