#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include "audio_encoder.h"

namespace gl {

enum class AudioKind {
  SystemMix,       // everything you hear (default output, loopback)
  Mic,             // default or chosen microphone
  ProcessOnly,     // one app and its child processes (game, Discord)
  AllButProcess,   // everything except one app's process tree
};

// One capture thread feeding one AAC track. Reopens the device if it vanishes
// (headset unplugged) and waits for the target app if it isn't running yet.
class AudioCapture {
 public:
  using PidFn = std::function<DWORD()>;
  ~AudioCapture() { stop(); }
  void start(std::string name, AudioKind kind, AudioTrackEncoder* enc, int64_t t0_100ns,
             PidFn pid = {}, std::wstring device_id = {});
  void stop();
  void set_mono(bool on) { mono_ = on; }  // before start: fold a mono mic into both ears
  bool active() const { return active_; }  // currently receiving from a device
  const std::string& name() const { return name_; }

 private:
  void run();
  bool capture_once();  // returns when the device fails or stop is requested

  std::string name_;
  AudioKind kind_ = AudioKind::SystemMix;
  AudioTrackEncoder* enc_ = nullptr;
  int64_t t0_ = 0;
  PidFn pid_;
  std::wstring device_id_;
  std::thread th_;
  bool mono_ = false;
  std::vector<float> mono_buf_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> active_{false};
  HANDLE wake_ = nullptr;
};

// The process loopback API needs Windows 10 2004 (build 19041).
bool process_loopback_supported();
DWORD find_process_root(const wchar_t* exe_name);  // top-most process of that name, 0 if none

}  // namespace gl
