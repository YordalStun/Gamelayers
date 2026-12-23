// Lobby Tapes friend server. Runs on Windows and Linux.
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif
#include "gl/log.h"
#include "gl/version.h"
#include "server.h"

using namespace gl;
using namespace gl::server;

static std::atomic<bool> g_stop{false};
static void on_signal(int) { g_stop = true; }

// Started from a terminal or by double-clicking, rather than by a service whose output ends up in a log.
static bool on_screen() {
#ifdef _WIN32
  return _isatty(_fileno(stdout)) != 0;
#else
  return isatty(STDOUT_FILENO) != 0;
#endif
}

// Double-clicked on Windows: the window would vanish with the message.
static int leave(int code) {
#ifdef _WIN32
  DWORD ids[2];
  if (on_screen() && GetConsoleProcessList(ids, 2) == 1) {
    std::printf("\nPress Enter to close.");
    std::getchar();
  }
#endif
  return code;
}

static void usage() {
  std::printf(
      "Lobby Tapes server %s\n\n"
      "Run it:\n"
      "  gl_server                           sets itself up the first time, then prints the line\n"
      "                                      that makes your app its owner\n"
      "  gl_server [--port 8443] [--bind ::]\n"
      "  gl_server --setup-code              print a new owner line (while there's no owner yet)\n\n"
      "Everything else is in the app under Crew > Admin. The same from here:\n"
      "  gl_server --invite                  the line to send friends\n"
      "  gl_server --address HOST[:PORT]     the address friends connect to\n"
      "  gl_server --new-device NAME         a line that signs NAME in on a new PC (also for a lost owner PC)\n"
      "  gl_server --make-owner NAME         give NAME the Admin pages\n"
      "  gl_server --reset-password NAME\n"
      "  gl_server --set-cap NAME GB\n"
      "  gl_server --remove NAME\n"
      "  gl_server --revoke FINGERPRINT\n"
      "  gl_server --test-encoder            how fast this machine makes videos smaller\n"
      "  gl_server --list-users | --status | --version\n\n"
      "With setup files instead of invites:\n"
      "  gl_server --init --host friends.example.net [--host 203.0.113.7] [--port 8443]\n"
      "  gl_server --create-group NAME\n"
      "  gl_server --add-user NAME --group NAME [--role member|owner] [--cap-gb 9]\n\n"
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

static int run(const std::vector<std::string>& a) {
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
  auto failed = [&] { std::fprintf(stderr, "%s\n", err.c_str()); return 1; };

  if (has("--init")) {
    auto r = FriendServer::init(o.data_dir, vals("--host"), o.port, &err);
    if (!r) { std::fprintf(stderr, "init failed: %s\n", err.c_str()); return 1; }
    std::printf("Set up in %s\nServer address: %s\n\nNext: start gl_server. It prints the line that makes your app its owner.\n",
                o.data_dir.string().c_str(), r->server_url.c_str());
    return 0;
  }

  const bool first = !FriendServer::is_set_up(o.data_dir);
  if (first) {
    // The first start sets everything up by itself; the address can be changed in the app.
    auto r = FriendServer::init(o.data_dir, vals("--host"), o.port, &err);
    if (!r) { std::fprintf(stderr, "Couldn't set up in %s: %s\n", o.data_dir.string().c_str(), err.c_str()); return 1; }
  }

  Log::init(o.data_dir / "logs", "server");
  FriendServer srv(o);
  if (!srv.open(&err)) return failed();

  auto print_user = [&](const NewUser& nu) {
    fs::path f = o.data_dir / "setup" / (nu.username + ".gl-cert");
    if (!atomic_write(f, nu.setup_json, &err)) return failed();
    std::printf("Setup file: %s\nDevice fingerprint: %s\n", f.string().c_str(), nu.fingerprint.c_str());
    if (!nu.temp_password.empty()) std::printf("Temporary password: %s (they change it at first sign-in)\n", nu.temp_password.c_str());
    return 0;
  };

  if (has("--setup-code")) {
    auto line = srv.setup_line(&err);
    if (!line) return failed();
    std::printf("%s\n", line->c_str());
    return 0;
  }
  if (has("--address")) {
    if (!srv.change_settings({{"public_address", val("--address")}}, &err)) return failed();
    std::printf("Friends connect to: %s\n", srv.status()["address"].get<std::string>().c_str());
    return 0;
  }
  if (has("--invite")) {
    auto lines = srv.invite_lines();
    if (lines.empty()) { std::fprintf(stderr, "There's no crew yet: start gl_server and set up your app first.\n"); return 1; }
    for (auto& [name, line] : lines) std::printf("%s: %s\n", name.c_str(), line.c_str());
    return 0;
  }
  if (has("--create-group")) {
    auto code = srv.create_group(val("--create-group"), &err);
    if (!code) return failed();
    std::printf("Crew created. Invite: %s\n", srv.invite_line(*code).c_str());
    return 0;
  }
  if (has("--add-user")) {
    double gb = std::stod(val("--cap-gb", "0"));
    auto nu = srv.add_user(val("--add-user"), val("--group"), val("--role", "member"), static_cast<int64_t>(gb * GB), &err);
    if (!nu) return failed();
    return print_user(*nu);
  }
  if (has("--new-device")) {
    auto line = srv.device_line(val("--new-device"), &err);
    if (!line) return failed();
    std::printf("Paste this in the app on the new PC, and use the usual password. It works once, for a day:\n%s\n", line->c_str());
    return 0;
  }
  if (has("--make-owner")) {
    if (!srv.make_owner(val("--make-owner"), &err)) return failed();
    std::printf("%s now has the Admin pages. The app shows them within a minute.\n", val("--make-owner").c_str());
    return 0;
  }
  if (has("--reset-password")) {
    auto pw = srv.reset_password(val("--reset-password"), &err);
    if (!pw) return failed();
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
  if (has("--remove")) {
    if (!srv.remove_user(val("--remove"), &err)) return failed();
    std::printf("Removed.\n");
    return 0;
  }
  if (has("--revoke")) {
    if (!srv.revoke_device(val("--revoke"), &err)) return failed();
    std::printf("Device revoked.\n");
    return 0;
  }
  if (has("--test-encoder")) {
    auto r = srv.encoder_test();
    std::printf("%s\n", r.dump(2).c_str());
    return r.contains("error") ? 1 : 0;
  }
  if (has("--list-users")) { std::printf("%s\n", srv.list_users().dump(2).c_str()); return 0; }
  if (has("--status")) { std::printf("%s\n", srv.status().dump(2).c_str()); return 0; }

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  if (!srv.start(&err)) return failed();
  std::printf("Lobby Tapes server %s on port %d. Press Ctrl+C to stop.\n", version_full().c_str(), srv.port());
  if (!srv.has_owner()) {
    // The line lets whoever has it take over the server, so it is shown on a
    // screen only, never where a service would write it to a log.
    if (on_screen()) {
      if (auto line = srv.setup_line(&err))
        std::printf("\nMake your app this server's owner: open Lobby Tapes > Crew > Connect > Self-hosted, and paste this line:\n\n  %s\n\n"
                    "It works once, until tomorrow. A new one appears each time the server starts.\n", line->c_str());
    } else {
      std::printf("No owner yet: run gl_server --setup-code for the line that makes your app its owner.\n");
    }
  }
  std::fflush(stdout);
  while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
  srv.stop();
  return 0;
}

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
  // argv loses letters that aren't in this PC's old code page, in folders and names.
  int n = 0;
  if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {
    args.clear();
    for (int i = 1; i < n; ++i) args.push_back(narrow(w[i]));
    LocalFree(w);
  }
#endif
  try {
    return leave(run(args));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return leave(1);
  }
}
