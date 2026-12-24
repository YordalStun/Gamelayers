#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "crew.h"

namespace gl {

// A video on its way up or down, as the Transfers page shows it.
struct Transfer {
  enum State { Waiting, Preparing, Running, Paused, Done, Failed };
  std::string key;          // the upload id, or the outbox key before there is one
  bool up = false;
  std::string title;        // "Pentakill", "League of Legends"
  std::string with;         // whose it is, or who it's for
  State state = Waiting;
  int64_t done = 0, total = 0;  // bytes (Preparing: permille)
  double rate = 0;          // bytes per second
  std::string note;         // why it's paused or failed
  int64_t changed_ms = 0;   // steady clock
  bool can_cancel = true;
};

// Every transfer in the app, whoever runs it. Thread-safe.
class TransferBoard {
 public:
  void put(Transfer t);                       // add, or replace the one with this key
  void state(const std::string& key, Transfer::State s, const std::string& note = {});
  void progress(const std::string& key, int64_t done, int64_t total);
  void remove(const std::string& key);
  void clear_finished();
  std::vector<Transfer> list() const;         // active first, newest finished next
  std::optional<Transfer> find(const std::string& key) const;
  void cancel(const std::string& key);        // asks whoever runs it to stop
  bool cancelled(const std::string& key) const;
  void forget_cancel(const std::string& key);
  int active() const;
  uint64_t version() const { return version_; }

 private:
  struct Row { Transfer t; int64_t mark_ms = 0, mark_done = 0; };
  mutable std::mutex mu_;
  std::map<std::string, Row> rows_;
  std::set<std::string> cancelled_;
  std::atomic<uint64_t> version_{0};
};

// What the app knows about the crew, shared by every screen: the latest data,
// the transfers and the download queue. Work happens on other threads; results
// come back on the thread that called start() (the UI thread).
class CrewHub {
 public:
  ~CrewHub() { stop(); }
  void start(HINSTANCE inst);
  void stop();
  // Called on the UI thread when there's new crew data (screens redraw).
  void on_data(std::function<void()> f) { listeners_.push_back(std::move(f)); }
  std::function<void(const std::wstring& title, const std::wstring& text)> on_notify;
  std::function<void()> on_wake_sync;                     // something is waiting to be sent

  const CrewData& data() const { return data_; }          // UI thread only
  bool loaded() const { return loaded_; }                 // asked the server at least once
  bool refreshing() const { return refreshing_; }
  void refresh();                                         // ask the server again, soon
  void set_demo(CrewData d, std::map<std::string, nlohmann::json> pages);  // screenshots: no server
  bool demo() const { return demo_; }

  TransferBoard& transfers() { return board_; }
  void download(const CrewVideo& v, std::function<void()> then = {}, bool first = false);
  void cancel(const std::string& key);
  void share(OutboxItem item);                            // send a clip to the crew
  bool in_game() const { return in_game_; }
  void set_in_game(bool on);                              // downloads wait while you play

  // Runs `work` on another thread, then `then` back here with what it returned.
  struct Answer { bool ok = false; std::string error; nlohmann::json body; };
  void run(std::function<Answer()> work, std::function<void(const Answer&)> then = {});
  // One call to the server. In a demo it answers from the prepared pages.
  void call(const std::string& method, const std::string& path, nlohmann::json body, std::function<void(const Answer&)> then = {});

 private:
  static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
  void post(std::function<void()> f);
  void take(CrewData d);
  void downloader();

  HWND hwnd_ = nullptr;
  std::vector<std::function<void()>> listeners_;
  CrewData data_;
  bool loaded_ = false, refreshing_ = false, again_ = false, demo_ = false;
  std::map<std::string, nlohmann::json> pages_;
  std::set<int64_t> told_asked_, told_ready_;             // requests already announced
  TransferBoard board_;

  struct Want { CrewVideo v; std::vector<std::function<void()>> then; };
  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<Want> queue_;
  std::string now_;                                       // being downloaded
  std::vector<std::function<void()>> now_then_;
  bool stop_ = false;
  std::atomic<bool> in_game_{false};
  std::thread th_;
};

}  // namespace gl
