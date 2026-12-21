#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include "d3d.h"
#include "scaler.h"
#include "win_abi.h"

namespace gl {

// Captures one window with Windows.Graphics.Capture. No thread of its own:
// the encoder calls grab() once per output frame and gets the newest frame.
class WindowCapture {
 public:
  ~WindowCapture() { stop(); }
  static bool supported();
  bool start(HWND hwnd, GpuDevice* gpu, bool cursor = true);
  void stop();

  // Puts the newest captured frame (if any arrived) into `dst`: copied when the sizes
  // match, scaled to fit on the GPU when they don't. Returns true if a new frame was put.
  bool grab(ID3D11Texture2D* dst, int dst_w, int dst_h);

  int width() const { return width_; }      // current content size
  int height() const { return height_; }
  bool closed() const { return closed_; }
  bool can_scale() const { return !scaler_.failed(); }
  int64_t frames() const { return frames_; }

 private:
  GpuDevice* gpu_ = nullptr;
  ComPtr<abi::IGraphicsCaptureItem> item_;
  ComPtr<abi::IDirect3DDevice> rt_device_;
  ComPtr<abi::IDirect3D11CaptureFramePool> pool_;
  ComPtr<abi::IGraphicsCaptureSession> session_;
  int width_ = 0, height_ = 0;
  int pool_w_ = 0, pool_h_ = 0;
  bool closed_ = false;
  int64_t frames_ = 0;
  GpuScaler scaler_;
};

}  // namespace gl
