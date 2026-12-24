#include "hdr.h"
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <format>
#include <vector>
#include "gl/log.h"

namespace gl {
namespace {

bool in_hdr_mode(IDXGIFactory1* factory, HMONITOR monitor, std::string* seen) {
  *seen = "not found";
  ComPtr<IDXGIAdapter1> a;
  for (UINT i = 0; factory->EnumAdapters1(i, a.ReleaseAndGetAddressOf()) == S_OK; ++i) {
    ComPtr<IDXGIOutput> o;
    for (UINT k = 0; a->EnumOutputs(k, o.ReleaseAndGetAddressOf()) == S_OK; ++k) {
      DXGI_OUTPUT_DESC d{};
      if (FAILED(o->GetDesc(&d)) || d.Monitor != monitor) continue;
      ComPtr<IDXGIOutput6> o6;
      DXGI_OUTPUT_DESC1 d1{};
      if (FAILED(o.As(&o6)) || FAILED(o6->GetDesc1(&d1))) { *seen = "this Windows can't say"; return false; }
      *seen = std::format("colour space {}, {} bits, up to {:.0f} nits", (int)d1.ColorSpace, d1.BitsPerColor, d1.MaxLuminance);
      return d1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    }
  }
  return false;
}

// "SDR content brightness" in Windows' display settings, for this screen. 0 if Windows won't say.
float sdr_white(HMONITOR monitor) {
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof mi;
  if (!GetMonitorInfoW(monitor, &mi)) return 0;
  UINT32 np = 0, nm = 0;
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return 0;
  std::vector<DISPLAYCONFIG_PATH_INFO> paths(np);
  std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths.data(), &nm, modes.data(), nullptr) != ERROR_SUCCESS) return 0;
  for (UINT32 i = 0; i < np; ++i) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof name, paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id};
    if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || std::wcscmp(name.viewGdiDeviceName, mi.szDevice) != 0) continue;
    DISPLAYCONFIG_SDR_WHITE_LEVEL w{};
    w.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof w, paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
    if (DisplayConfigGetDeviceInfo(&w.header) != ERROR_SUCCESS) return 0;
    return (float)w.SDRWhiteLevel / 1000.f;
  }
  return 0;
}

}  // namespace

void HdrWatch::start(HWND hwnd) {
  stop();
  hwnd_ = hwnd;
  monitor_ = nullptr;
  factory_.Reset();
  said_.clear();
  stop_ = false;
  look();
  th_ = std::thread([this] {
    std::unique_lock lk(mu_);
    while (!wake_.wait_for(lk, std::chrono::milliseconds(1500), [this] { return stop_; })) look();
  });
}

void HdrWatch::stop() {
  { std::lock_guard lk(mu_); stop_ = true; }
  wake_.notify_all();
  if (th_.joinable()) th_.join();
}

// HDR can be switched on or off, its brightness slider moved, or the game put on another screen.
void HdrWatch::look() {
  const HMONITOR m = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
  std::string seen;
  // A factory keeps the screens as they were when it was made, and says when that's out of date.
  if (!factory_ || !factory_->IsCurrent() || m != monitor_) {
    factory_.Reset();
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory_)))) { white_ = 0; return; }
    monitor_ = m;
    hdr_ = in_hdr_mode(factory_.Get(), m, &seen);
  }
  float w = 0;
  if (hdr_) {
    w = sdr_white(m);
    w = w > 0 ? std::clamp(w, 1.f, 12.5f) : 2.5f;  // 200 nits, Windows' usual
  }
  white_ = w;
  std::string say = w > 0 ? std::format("HDR, ordinary white is {:.0f} nits: recording it in normal colours", w * 80) : std::string("normal colours");
  if (say == said_) return;
  log_info("screen: {}{}", say, seen.empty() ? seen : " (" + seen + ")");
  said_ = say;
}

}  // namespace gl
