#pragma once
#include <d3d11.h>
#include <wrl/client.h>
#include <mutex>
#include <string>

namespace gl {
using Microsoft::WRL::ComPtr;

// The D3D11 device shared by capture and the encoder. All immediate-context
// work takes `lock`; FFmpeg is handed the same lock.
struct GpuDevice {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  std::recursive_mutex lock;
  std::string adapter_name;
  unsigned vendor_id = 0;   // 0x10DE = NVIDIA
  double memory_gb = 0;     // its own memory; a card that borrows the PC's has next to none
  bool create(HMONITOR prefer_monitor = nullptr);
};
}
