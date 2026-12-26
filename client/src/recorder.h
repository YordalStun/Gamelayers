#pragma once
#include <windows.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "audio_capture.h"
#include "audio_encoder.h"
#include "capture_wgc.h"
#include "d3d.h"
#include "gl/config.h"
#include "gl/live_mix.h"
#include "gl/session.h"
#include "muxer.h"
#include "video_encoder.h"

namespace gl {

struct RecordTarget {
  GameEntry game;
  HWND hwnd = nullptr;
  DWORD pid = 0;
};

// Records one game session: one MP4 (a new part only if the game changes resolution), five
// audio tracks and the full mix of them, markers in session.json. The MP4 can be watched as
// soon as stop() returns.
class Recorder {
 public:
  ~Recorder();
  bool start(const RecordTarget& t, const Config& cfg, std::string* err = nullptr);
  // Stops and finishes the files. Moments, but seconds in rare cases: call off the UI thread.
  // The Library's pictures come after it: make_pictures.
  Session stop();
  bool recording() const { return running_; }

  int64_t elapsed_ms() const;
  void add_marker(Marker m);
  void set_extra(const std::string& key, const nlohmann::json& value);
  Session snapshot() const;
  fs::path folder() const { return dir_; }
  std::string status_line() const;  // "Recording 12:03 · h264_nvenc · 1920x1080"

 private:
  struct Part {
    std::unique_ptr<VideoEncoder> video;
    std::unique_ptr<Muxer> mux;
    int64_t start_100ns = 0;
    int64_t first_frame = 0;  // video pts offset (1/fps)
    int64_t audio_offset = 0; // audio pts offset (1/48000)
    MediaFile file;
  };
  bool open_part(int w, int h, std::string* err);
  void close_part();
  void video_loop();
  void save_session_locked();

  Config cfg_;
  RecordTarget target_;
  fs::path dir_;
  GpuDevice gpu_;
  WindowCapture capture_;
  std::vector<std::unique_ptr<AudioTrackEncoder>> audio_;
  std::unique_ptr<LiveMix> mix_;  // feeds audio_[0], the full mix
  std::vector<std::unique_ptr<AudioCapture>> sources_;

  mutable std::mutex part_mu_;  // guards part_ (audio sinks write into it)
  std::unique_ptr<Part> part_;
  int part_count_ = 0;

  mutable std::mutex session_mu_;
  Session session_;
  int64_t last_save_ = 0;

  std::thread video_thread_;
  std::atomic<bool> running_{false};
  std::atomic<bool> stop_{false};
  int64_t t0_ = 0;          // QPC 100 ns at recording start
  int64_t t0_unix_ms_ = 0;
  std::atomic<int64_t> frames_{0};
  std::atomic<int64_t> dup_frames_{0};
};

// The pictures the Library shows of a match, taken from its finished video.
void make_pictures(const fs::path& session_dir, Session s);

// Finish sessions a crash left behind: repair whatever the recording holds.
void recover_sessions(const fs::path& recordings_dir);

}  // namespace gl
