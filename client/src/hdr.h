#pragma once
#include <windows.h>
#include <dxgi1_6.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include "d3d.h"

namespace gl {

// Whether a window is on a screen that's in HDR mode, and how bright ordinary white is there.
// On such a screen Windows makes everything brighter than a normal picture can hold: a capture
// in normal colours comes out blown out. So it's captured in HDR and converted (see GpuScaler).
class HdrWatch {
 public:
  ~HdrWatch() { stop(); }
  // Looks at once, then goes on looking on a thread of its own: Windows can take longer to answer
  // than a frame lasts.
  void start(HWND hwnd);
  void stop();
  // The brightness of ordinary white in the captured picture (1 = 80 nits, 3 = 240 nits), or 0 when
  // the screen isn't in HDR mode.
  float white() const { return white_; }

 private:
  void look();
  HWND hwnd_ = nullptr;
  ComPtr<IDXGIFactory1> factory_;
  HMONITOR monitor_ = nullptr;
  bool hdr_ = false;
  std::string said_;  // the last thing written in the log
  std::atomic<float> white_{0};
  std::mutex mu_;
  std::condition_variable wake_;
  bool stop_ = false;
  std::thread th_;
};

}  // namespace gl
