#pragma once
#include <string>
#include <vector>
#include "gl/util.h"

namespace gl::server {

// A server that ends with this code has a newer version waiting. The program that started it (main.cpp)
// puts that one in place and starts it. An older program may be doing that, so the number, the file
// names here and what's in state.json have to keep working.
constexpr int kNextVersion = 75;

#ifdef _WIN32
inline constexpr const char* kServerFile = "gl_server.exe";
inline constexpr const char* kThisSystem = "win64";
#else
inline constexpr const char* kServerFile = "gl_server";
inline constexpr const char* kThisSystem = "linux-x64";
#endif

struct VersionState {
  int build = 0;      // what an update put in `home`; 0 = nothing
  int from = 0;       // the one before it
  std::string old;    // the folder with the files from before, while the new version is on trial
  bool trial = false; // it hasn't shown yet that it runs
  int tries = 0;      // starts while on trial
  int next = 0;       // unpacked and checked, goes in at the next start
  std::vector<int> bad;  // didn't run here: never again without being asked
  int failed = 0;     // the last one that didn't, for the owner to see
  bool told = true;   // the owner's log knows about the last change
};

// Which version of the server runs, on disk. An update goes into `home` and is on trial until it has
// run for a little while. If it doesn't get that far, the files (and the database, if the new version
// changed how it's laid out) go back to how they were.
//
// Windows: home is the folder the server is in. The program keeps its place, because the firewall
// lets a program in by where it is. Linux: a folder in the data folder, because a service usually
// can't write where its program is; the installed program then starts the one in there.
class Versions {
 public:
  Versions(fs::path home, fs::path data_dir);
  static fs::path home_for(const fs::path& data_dir);

  VersionState load() const;
  bool writable(std::string* err) const;         // can updates be put here?
  fs::path incoming(int build) const;            // where a new version is unpacked
  fs::path exe() const { return home_ / kServerFile; }

  // ---- by the running server
  void ready(int build);    // unpacked and checked in incoming(build)
  void confirm(int build);  // it runs: the version before it can go
  void forgive(int build);  // the owner asked for it again
  void set_told();

  // ---- by the program that starts the server, while no server runs
  void begin(int own_build);     // once, first: notices when somebody put another version in by hand
  void settle();                 // takes back a version that keeps failing, puts a waiting one in
  bool elsewhere() const;        // the server to run is exe(), not this program
  void take_back();              // the version on trial goes, the one before it returns
  void starting();               // counts a start on trial

 private:
  void save(const VersionState& s) const;
  bool swap_in(VersionState& s, int build);
  bool cut_off(const VersionState& s) const;
  void keep_database() const;
  void restore_database() const;
  void tidy(const VersionState& s) const;
  fs::path dir() const { return home_ / "update"; }

  fs::path home_, data_;
  bool moved_ = false;  // this program changed what's in home
};

}  // namespace gl::server
