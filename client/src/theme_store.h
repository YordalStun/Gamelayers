#pragma once
#include <windows.h>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "gl/themes.h"
#include "gl/util.h"

namespace gl {

// Themes from the `themes` folder in our GitHub project: the list, what's on this PC, and getting one. A new theme
// shows up without an app update. Its videos are only fetched when somebody picks it. Any thread may call it.
class ThemeStore {
 public:
  explicit ThemeStore(fs::path folder);  // %LOCALAPPDATA%\LobbyTapes\themes
  ~ThemeStore() { stop(); }
  ThemeStore(const ThemeStore&) = delete;
  ThemeStore& operator=(const ThemeStore&) = delete;

  void start(HWND notify, UINT msg);  // msg: something changed
  void stop();
  void look(bool now = false);        // for new themes: at most every few hours, unless somebody's looking

  struct Item : themes::Theme {
    fs::path folder;          // where its files are on this PC
    bool shows = false;       // its picture is here: it can be picked
    bool whole = false;       // everything is here
    bool busy = false;        // being downloaded
    bool needs_app = false;   // this app is too old for it
    int percent = 0;
    int pages = 0;            // how many of its pictures and backgrounds are here
    std::string error;
  };
  std::vector<Item> list() const;     // in the order they're shown
  std::optional<Item> item(const std::string& id) const;
  std::string error() const;          // no list yet, and why
  void get(const std::string& id);    // all of it

 private:
  struct Job { enum { Look, Get } what; std::string id; };
  void run();
  void look_now();
  bool get_file(const themes::Theme& t, const themes::File& f, std::string* why);
  void get_now(const std::string& id);
  Item describe(const themes::Theme& t) const;  // with mu_ held
  void changed() const { if (hwnd_) PostMessageW(hwnd_, msg_, 0, 0); }

  fs::path dir_;
  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::thread th_;
  bool stop_ = false, looking_ = false;
  int64_t looked_ms_ = 0;
  std::vector<Job> jobs_;
  std::set<std::string> busy_;
  std::map<std::string, std::string> errors_;
  std::map<std::string, int> percent_;
  std::set<std::string> here_;        // "<theme>/<file>/<sha256>", checked once
  themes::Index index_;
  std::string from_, error_;
};

}  // namespace gl
