// Lobby Tapes friend server. Runs on Windows and Linux.
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#include "gl/log.h"
#include "gl/version.h"
#include "server.h"

using namespace gl;
using namespace gl::server;

static std::atomic<bool> g_stop{false};
static void on_signal(int) { g_stop = true; }

static void usage() {
  std::printf(
      "Lobby Tapes server %s\n\n"
      "Setup (once):\n"
      "  gl_server --init --host friends.example.net [--host 203.0.113.7] [--port 8443]\n"
      "  gl_server --accept-admin            approve the admin panel that just connected\n\n"
      "Run:\n"
      "  gl_server [--port 8443] [--bind ::]\n\n"
      "Manage (console):\n"
      "  gl_server --create-group NAME\n"
      "  gl_server --add-user NAME --group NAME [--role member|owner] [--cap-gb 9]\n"
      "  gl_server --new-device NAME         new setup file for a new PC\n"
      "  gl_server --reset-password NAME\n"
      "  gl_server --set-cap NAME GB\n"
      "  gl_server --revoke FINGERPRINT\n"
      "  gl_server --list-users | --status | --version\n\n"
      "All commands take --data DIR (default: %s).\n",
      version_full().c_str(),
#ifdef _WIN32
      "%ProgramData%\\LobbyTapesServer"
#else
      "./gl-data"
#endif
  );
}

static fs::path default_data_dir() {
#ifdef _WIN32
  const char* pd = std::getenv("ProgramData");
  const fs::path base = pd ? pd : "C:\\ProgramData";
  std::error_code ec;  // a server set up under the old name keeps its folder
  if (fs::exists(base / "GameLayersServer" / "ca.pem", ec)) return base / "GameLayersServer";
  return base / "LobbyTapesServer";
#else
  return fs::path("gl-data");
#endif
}

int main(int argc, char** argv) {
  std::vector<std::string> a(argv + 1, argv + argc);
  auto has = [&](const char* f) { for (auto& x : a) if (x == f) return true; return false; };
  auto val = [&](const char* f, const std::string& def = "") {
    for (size_t i = 0; i + 1 < a.size(); ++i) if (a[i] == f) return a[i + 1];
    return def;
  };
  auto vals = [&](const char* f) { std::vector<std::string> v; for (size_t i = 0; i + 1 < a.size(); ++i) if (a[i] == f) v.push_back(a[i + 1]); return v; };

  if (has("--version")) { std::printf("%s\n", version_full().c_str()); return 0; }
  if (has("--help") || has("-h")) { usage(); return 0; }

  Options o;
  o.data_dir = val("--data", default_data_dir().string());
  o.port = std::stoi(val("--port", "8443"));
  o.bind = val("--bind", "::");  // IPv6 and IPv4 (falls back to IPv4 only)
  std::string err;

  if (has("--init")) {
    auto r = FriendServer::init(o.data_dir, vals("--host"), o.port, &err);
    if (!r) { std::fprintf(stderr, "init failed: %s\n", err.c_str()); return 1; }
    std::printf("Set up in %s\nServer address: %s\nAdmin setup file: %s\n\n"
                "Next: open the admin panel with that file, then run --accept-admin here.\n",
                o.data_dir.string().c_str(), r->server_url.c_str(), r->admin_setup_file.string().c_str());
    return 0;
  }

  Log::init(o.data_dir / "logs", "server");
  FriendServer srv(o);
  if (!srv.open(&err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }

  auto print_user = [&](const NewUser& nu) {
    fs::path f = o.data_dir / "setup" / (nu.username + ".gl-cert");
    if (!atomic_write(f, nu.setup_json, &err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("Setup file: %s\nDevice fingerprint: %s\n", f.string().c_str(), nu.fingerprint.c_str());
    if (!nu.temp_password.empty()) std::printf("Temporary password: %s (they change it at first sign-in)\n", nu.temp_password.c_str());
    return 0;
  };

  if (has("--accept-admin")) {
    auto p = srv.accept_admin(&err);
    if (!p) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("Admin key %s... accepted.\n\nAdd this to your authenticator app:\n  %s\n  secret: %s\n\nRecovery codes (each works once, keep them safe):\n",
                p->admin_fingerprint.substr(0, 16).c_str(), p->totp_uri.c_str(), p->totp_secret_b32.c_str());
    for (auto& c : p->recovery_codes) std::printf("  %s\n", c.c_str());
    return 0;
  }
  if (has("--create-group")) {
    auto code = srv.create_group(val("--create-group"), &err);
    if (!code) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("Group created. Invite code: %s\n", code->c_str());
    return 0;
  }
  if (has("--add-user")) {
    double gb = std::stod(val("--cap-gb", "9"));
    auto nu = srv.add_user(val("--add-user"), val("--group"), val("--role", "member"), static_cast<int64_t>(gb * GB), &err);
    if (!nu) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    return print_user(*nu);
  }
  if (has("--new-device")) {
    auto nu = srv.issue_device(val("--new-device"), &err);
    if (!nu) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    return print_user(*nu);
  }
  if (has("--reset-password")) {
    auto pw = srv.reset_password(val("--reset-password"), &err);
    if (!pw) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("Temporary password: %s\n", pw->c_str());
    return 0;
  }
  if (has("--set-cap")) {
    std::string user = val("--set-cap");
    std::string gb;
    for (size_t i = 0; i + 2 < a.size(); ++i) if (a[i] == "--set-cap") gb = a[i + 2];
    if (gb.empty() || !srv.set_weekly_cap(user, static_cast<int64_t>(std::stod(gb) * GB), &err)) { std::fprintf(stderr, "%s\n", err.empty() ? "usage: --set-cap NAME GB" : err.c_str()); return 1; }
    std::printf("Weekly cap for %s set to %s GB\n", user.c_str(), gb.c_str());
    return 0;
  }
  if (has("--revoke")) {
    if (!srv.revoke_device(val("--revoke"), &err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("Device revoked.\n");
    return 0;
  }
  if (has("--list-users")) { std::printf("%s\n", srv.list_users().dump(2).c_str()); return 0; }
  if (has("--status")) { std::printf("%s\n", srv.status().dump(2).c_str()); return 0; }

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  if (!srv.start(&err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
  std::printf("Lobby Tapes server %s on port %d. Press Ctrl+C to stop.\n", version_full().c_str(), srv.port());
  if (auto p = srv.pending_admin(); p && !p->empty()) std::printf("An admin is waiting for approval: run --accept-admin\n");
  while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
  srv.stop();
  return 0;
}
