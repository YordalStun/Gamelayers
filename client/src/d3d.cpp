#include "d3d.h"
#include <dxgi1_2.h>
#include "gl/log.h"
#include "gl/util.h"

namespace gl {

bool GpuDevice::create(HMONITOR prefer_monitor) {
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
  // Use the adapter driving the game's monitor; capture across adapters is slow.
  ComPtr<IDXGIAdapter1> chosen, first;
  for (UINT i = 0;; ++i) {
    ComPtr<IDXGIAdapter1> a;
    if (factory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
    DXGI_ADAPTER_DESC1 d{};
    a->GetDesc1(&d);
    if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
    if (!first) first = a;
    if (prefer_monitor) {
      for (UINT o = 0;; ++o) {
        ComPtr<IDXGIOutput> out;
        if (a->EnumOutputs(o, &out) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_OUTPUT_DESC od{};
        out->GetDesc(&od);
        if (od.Monitor == prefer_monitor) { chosen = a; break; }
      }
    }
    if (chosen) break;
  }
  if (!chosen) chosen = first;
  UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
  D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
  HRESULT hr = D3D11CreateDevice(chosen.Get(), chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                 levels, 2, D3D11_SDK_VERSION, &device, nullptr, &context);
  if (FAILED(hr)) {
    // Some drivers refuse VIDEO_SUPPORT; NVENC doesn't need it.
    flags &= ~D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    hr = D3D11CreateDevice(chosen.Get(), chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                           levels, 2, D3D11_SDK_VERSION, &device, nullptr, &context);
  }
  if (FAILED(hr)) {
    // No usable GPU (VM, CI runner): Windows' software rasteriser still lets
    // the pipeline run, with the Media Foundation encoder.
    chosen.Reset();
    hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
                           D3D11_SDK_VERSION, &device, nullptr, &context);
    if (SUCCEEDED(hr)) { adapter_name = "Microsoft Basic Render (software)"; vendor_id = 0x1414; }
  }
  if (FAILED(hr)) {
    log_error("D3D11CreateDevice failed: 0x{:08X}", (unsigned)hr);
    return false;
  }
  ComPtr<ID3D10Multithread> mt;
  if (SUCCEEDED(context.As(&mt))) mt->SetMultithreadProtected(TRUE);
  if (chosen) {
    DXGI_ADAPTER_DESC1 d{};
    chosen->GetDesc1(&d);
    adapter_name = narrow(d.Description);
    vendor_id = d.VendorId;
    memory_gb = d.DedicatedVideoMemory / double(1 << 30);
  }
  log_info("GPU: {} (vendor 0x{:04X}, {:.1f} GB)", adapter_name, vendor_id, memory_gb);
  return true;
}

}  // namespace gl
