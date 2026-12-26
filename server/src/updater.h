#pragma once
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <nlohmann/json.hpp>
#include "gl/update.h"
#include "versions.h"

namespace gl::server {

// What the updater needs to know from the server, and does through it.
struct UpdateHost {
  std::function<bool()> by_itself;      // the owner's setting
  std::function<std::string()> hold;    // why now isn't a good moment; empty = it is
  std::function<void(const std::string& who, const std::string& what)> log;  // the owner's log
  std::function<void()> restart;        // end this server so the next version can start
};

// Keeps the server up to date from our releases on GitHub. It only ever gets a higher build from our own
// project: nobody, not even the owner's app, can tell it what to download or from where.
class Updater {
 public:
  Updater(UpdateHost host, fs::path home, fs::path data_dir, int running_build);
  ~Updater();
  void start();
  void stop();
  void look();                             // now, instead of in a few hours
  void install(const std::string& who);    // get it if needed and start it, whatever else is going on
  nlohmann::json status();

  // Tests use a server on this machine instead of GitHub: LOBBYTAPES_UPDATE_URL=http://127.0.0.1:<port>/<path>.
  // Any other address is ignored.
  static bool testing();

 private:
  enum class What { Idle, Looking, Getting, Ready, Restarting };
  void run();
  bool find();   // asks for the list
  bool fetch();  // downloads, checks and unpacks what find() found
  bool pause(int ms);  // false when stopping
  void say(What w, const std::string& trouble = {});
  bool trouble(const std::string& t) { say(What::Idle, t); return false; }

  UpdateHost host_;
  Versions versions_;
  int running_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::thread thread_;
  bool stop_ = false, look_ = false, install_ = false;
  What what_ = What::Idle;
  std::string trouble_, holding_;
  UpdateInfo found_;  // build 0 = nothing newer
  bool ready_ = false;
  uint64_t done_ = 0, total_ = 0;
  int64_t looked_ms_ = 0;
};

}  // namespace gl::server
