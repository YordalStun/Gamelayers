#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "game_adapter.h"
#include "gl/pack_index.h"
#include "gl/pack_io.h"

namespace gl {

// Game packs from our GitHub folder: the list, the ones on this PC, and getting, updating and removing
// them. They are only data; the app needs no update for a new one. Any thread may call it.
class PackStore {
 public:
  explicit PackStore(fs::path folder, const fs::path& test_packs = {});  // %LOCALAPPDATA%\LobbyTapes\packs. test_packs: the list comes from there
  ~PackStore() { stop(); }
  PackStore(const PackStore&) = delete;
  PackStore& operator=(const PackStore&) = delete;

  void start(HWND notify, UINT msg);  // msg: something changed
  void stop();
  void look(bool now = false);  // for new and changed packs: at most every few hours, unless somebody's looking

  struct Item : packs::StorePack {
    bool here = false;       // on this PC
    bool newer = false;      // an update is out
    bool busy = false;       // being downloaded
    bool needs_app = false;  // this app is too old for it
    bool built_in = false;   // comes with the app
    std::string error;       // the last try went wrong
  };
  struct List {
    std::vector<Item> packs;  // by name
    bool looking = false;
    std::string error;        // no list yet, and why
  };
  List list() const;
  std::optional<Item> item(const std::string& id) const;
  std::optional<packs::Pack2> pack(const std::string& id) const;  // one that's on this PC

  void get(const std::string& id);  // download, or update
  void remove(const std::string& id);

  // The pack on this PC for a running game.
  std::optional<packs::Pack2> for_game(const std::string& exe, const std::string& title, const std::string& name) const;
  // Its connection. exe: the program's full path, for the places in the pack.
  std::unique_ptr<GameAdapter> connect(const packs::Pack2& p) const;

  // Where a game is, from when it ran: its settings can be switched on while it's closed.
  void seen(const std::string& id, const std::wstring& exe);
  // Switches on what the pack needs. True if a file changed: the game has to start again for it.
  bool switch_on(const packs::Pack2& p);
  bool waits_for_game(const packs::Pack2& p) const;  // has something to switch on, but the game's place isn't known yet

  // One offer for each game, after its first recording.
  std::optional<Item> offer(const std::string& exe, const std::string& title, const std::string& name) const;
  void offered(const std::string& id);

  // When the game last told us something (unix ms); 0: never.
  int64_t heard(const std::string& id) const;
  void heard_now(const std::string& id);

  std::map<std::string, std::string> answers(const std::string& id) const;  // the player's name in the game, ...
  void answer(const std::string& id, const std::string& name, const std::string& text);

 private:
  struct Job { enum { Look, Get } what; std::string id; };
  void run();
  void look_now();
  void get_now(const std::string& id);
  void load();
  void save_state();  // with mu_ held
  void changed() const { if (hwnd_) PostMessageW(hwnd_, msg_, 0, 0); }
  Item describe(const packs::StorePack& p) const;  // with mu_ held

  fs::path dir_;
  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::thread th_;
  bool stop_ = false, looking_ = false;
  std::vector<Job> jobs_;
  packs::PackIndex index_;
  std::string from_;  // where that list came from (branch), for the packs themselves
  std::string error_;
  int64_t looked_ms_ = 0;
  std::map<std::string, packs::Pack2> here_;
  std::set<std::string> busy_;
  std::map<std::string, std::string> errors_;
  nlohmann::json state_;  // {"token", "answers": {id: {name: text}}, "offered": [id], "exe": {id: path}}
  packs::Places user_;
};

}  // namespace gl
