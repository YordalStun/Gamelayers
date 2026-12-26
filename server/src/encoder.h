#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/util.h"
#include "settings.h"

namespace gl::server {

struct MediaInfo {
  std::string codec;
  int width = 0, height = 0, audio_tracks = 0;
  double fps = 0, seconds = 0;
};

// ffmpeg and ffprobe, wherever they were found. Also used by the tests.
class Tools {
 public:
  Tools();
  bool ready() const { return !ffmpeg_.empty() && !ffprobe_.empty(); }
  std::optional<MediaInfo> probe(const fs::path& file) const;
  // One line per audio track, each with a checksum of the audio exactly as stored.
  std::string audio_checksums(const fs::path& file) const;
  std::vector<std::string> encoders_for(const std::string& codec) const;  // the ones this ffmpeg has, best first
  std::vector<std::string> command(const fs::path& in, const fs::path& out, const MediaInfo& src, const EncodeTarget& t,
                                   const std::string& encoder) const;
  std::string ffmpeg() const { return ffmpeg_.string(); }

 private:
  fs::path ffmpeg_, ffprobe_;
  mutable std::mutex mu_;
  mutable std::string encoders_;  // `ffmpeg -encoders`, asked once
};

// What the encoder needs from the server around it.
struct EncodeHost {
  struct Job { std::string id, name; fs::path file; int64_t bytes = 0; double seconds = 0; };
  std::function<RunSettings()> settings;
  std::function<std::vector<Job>()> waiting;                    // shared games not looked at yet, oldest first
  std::function<std::string()> hold;                            // "" or why to stand aside ("a friend is sending a video")
  std::function<bool(const std::string& id, const fs::path& made, int64_t bytes, const std::string& note)> replace;  // false: in use, try again
  std::function<bool(const std::string& id)> still_there;
  std::function<void(const std::string& id, const std::string& state, const std::string& note)> mark;  // skipped | failed
  std::function<std::optional<std::string>(const std::string&)> load;
  std::function<void(const std::string&, const std::string&)> save;
};

// Makes shared games smaller in the quiet hours: one at a time, at the lowest
// priority, paused while friends send videos. Sound is copied, never encoded,
// and compared bit for bit before the smaller file takes the original's place.
class Encoder {
 public:
  Encoder(EncodeHost host, fs::path work_dir);
  ~Encoder() { stop(); }
  void start();
  void stop();
  void wake();
  void run_now();        // work through the queue now, whatever the time
  void stop_job();       // stop what's running (it goes back in the queue) and end run_now
  bool start_test(std::string* err);  // measures this machine; results appear in status()
  nlohmann::json run_test();          // the same, waiting for it (console)
  nlohmann::json status() const;
  const Tools& tools() const { return tools_; }

 private:
  void loop();
  void encode(const EncodeHost::Job& job, const EncodeTarget& target);
  std::optional<EncodeHost::Job> next_job(const RunSettings& s, int64_t window_left_ms);
  int64_t window_left_ms(const RunSettings& s) const;  // 0 = not now
  double speed(const EncodeTarget& t) const;           // seconds of video per second of work; 0 = unknown
  void learn_speed(const EncodeTarget& t, double x);
  std::string encoder_for(const std::string& codec) const;
  void say(const std::string& s);

  EncodeHost host_;
  fs::path work_;
  Tools tools_;
  std::thread th_;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::atomic<bool> run_{false}, now_{false}, cancel_{false}, testing_{false}, want_test_{false};
  bool woken_ = false;
  std::string state_text_, current_;
  double progress_ = 0;
  nlohmann::json test_;                 // last speed test
  std::map<std::string, double> learned_;  // codec -> speed at 720p, from real work
};

}  // namespace gl::server
