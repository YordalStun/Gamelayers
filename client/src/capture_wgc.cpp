#include "capture_wgc.h"
#include <roapi.h>
#include <winstring.h>
#include <algorithm>
#include "gl/log.h"

namespace gl {
namespace {

template <typename T>
HRESULT factory(const wchar_t* cls, T** out) {
  HSTRING_HEADER hdr;
  HSTRING s = nullptr;
  HRESULT hr = WindowsCreateStringReference(cls, (UINT32)wcslen(cls), &hdr, &s);
  if (FAILED(hr)) return hr;
  return RoGetActivationFactory(s, __uuidof(T), reinterpret_cast<void**>(out));
}

constexpr const wchar_t* kItem = L"Windows.Graphics.Capture.GraphicsCaptureItem";
constexpr const wchar_t* kPool = L"Windows.Graphics.Capture.Direct3D11CaptureFramePool";
constexpr const wchar_t* kSession = L"Windows.Graphics.Capture.GraphicsCaptureSession";

}  // namespace

bool WindowCapture::supported() {
  RoInitialize(RO_INIT_MULTITHREADED);
  ComPtr<abi::IGraphicsCaptureSessionStatics> st;
  if (FAILED(factory(kSession, st.GetAddressOf()))) return false;
  abi::boolean_t ok = 0;
  return SUCCEEDED(st->IsSupported(&ok)) && ok;
}

bool WindowCapture::start(HWND hwnd, GpuDevice* gpu, bool cursor) {
  stop();
  gpu_ = gpu;
  closed_ = false;
  RoInitialize(RO_INIT_MULTITHREADED);  // fine if already initialised

  ComPtr<abi::IGraphicsCaptureItemInterop> interop;
  HRESULT hr = factory(kItem, interop.GetAddressOf());
  if (FAILED(hr)) { log_error("capture: no GraphicsCaptureItem factory 0x{:08X}", (unsigned)hr); return false; }
  hr = interop->CreateForWindow(hwnd, __uuidof(abi::IGraphicsCaptureItem), reinterpret_cast<void**>(item_.GetAddressOf()));
  if (FAILED(hr)) { log_error("capture: CreateForWindow 0x{:08X}", (unsigned)hr); return false; }

  ComPtr<IDXGIDevice> dxgi;
  gpu->device.As(&dxgi);
  ComPtr<IInspectable> insp;
  hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), insp.GetAddressOf());
  if (FAILED(hr)) { log_error("capture: CreateDirect3D11DeviceFromDXGIDevice 0x{:08X}", (unsigned)hr); return false; }
  insp.As(&rt_device_);

  abi::SizeInt32 size{};
  item_->get_Size(&size);
  width_ = pool_w_ = std::max(1, size.Width);
  height_ = pool_h_ = std::max(1, size.Height);

  ComPtr<abi::IDirect3D11CaptureFramePoolStatics2> ps;
  hr = factory(kPool, ps.GetAddressOf());
  if (FAILED(hr)) { log_error("capture: no frame pool factory 0x{:08X}", (unsigned)hr); return false; }
  hdr_.start(hwnd);
  if (hdr_.white() > 0) {
    std::lock_guard lk(gpu->lock);
    scaler_.prepare(gpu);
  }
  pool_format_ = format();
  hr = ps->CreateFreeThreaded(rt_device_.Get(), pool_format_, 2, {pool_w_, pool_h_}, pool_.GetAddressOf());
  if (FAILED(hr)) { log_error("capture: CreateFreeThreaded 0x{:08X}", (unsigned)hr); return false; }
  hr = pool_->CreateCaptureSession(item_.Get(), session_.GetAddressOf());
  if (FAILED(hr)) { log_error("capture: CreateCaptureSession 0x{:08X}", (unsigned)hr); return false; }

  ComPtr<abi::IGraphicsCaptureSession2> s2;
  if (SUCCEEDED(session_.As(&s2))) s2->put_IsCursorCaptureEnabled(cursor ? 1 : 0);
  ComPtr<abi::IGraphicsCaptureSession3> s3;
  if (SUCCEEDED(session_.As(&s3))) {
    // Windows 11: hide the yellow capture border. Older builds refuse; that's fine.
    HRESULT b = s3->put_IsBorderRequired(0);
    if (FAILED(b)) log_info("capture: border can't be hidden on this Windows (0x{:08X})", (unsigned)b);
  }
  hr = session_->StartCapture();
  if (FAILED(hr)) { log_error("capture: StartCapture 0x{:08X}", (unsigned)hr); return false; }
  log_info("capture: started, window {}x{}", width_, height_);
  return true;
}

void WindowCapture::stop() {
  hdr_.stop();
  ComPtr<abi::IClosable> c;
  if (session_ && SUCCEEDED(session_.As(&c))) c->Close();
  c.Reset();
  if (pool_ && SUCCEEDED(pool_.As(&c))) c->Close();
  session_.Reset();
  pool_.Reset();
  item_.Reset();
  rt_device_.Reset();
}

bool WindowCapture::grab(ID3D11Texture2D* dst, int dst_w, int dst_h) {
  if (!pool_) return false;
  ComPtr<abi::IDirect3D11CaptureFrame> newest;
  for (;;) {
    ComPtr<abi::IDirect3D11CaptureFrame> f;
    HRESULT hr = pool_->TryGetNextFrame(f.GetAddressOf());
    if (FAILED(hr)) {
      if (hr == (HRESULT)0x80000013L /* RO_E_CLOSED */ || hr == HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE)) closed_ = true;
      break;
    }
    if (!f) break;
    newest = f;
  }
  if (!newest) return false;

  abi::SizeInt32 cs{};
  newest->get_ContentSize(&cs);
  if (cs.Width > 0 && cs.Height > 0) { width_ = cs.Width; height_ = cs.Height; }

  ComPtr<abi::IDirect3DSurface> surf;
  newest->get_Surface(surf.GetAddressOf());
  ComPtr<abi::IDirect3DDxgiInterfaceAccess> access;
  ComPtr<ID3D11Texture2D> tex;
  if (!surf || FAILED(surf.As(&access)) || FAILED(access->GetInterface(IID_PPV_ARGS(&tex)))) return false;

  bool put = true;
  {
    std::lock_guard lk(gpu_->lock);
    D3D11_TEXTURE2D_DESC sd{};
    tex->GetDesc(&sd);
    // A picture from before HDR was switched still has the old kind of pixels.
    const bool hdr = sd.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (hdr) put = scaler_.draw(gpu_, tex.Get(), width_, height_, dst, dst_w, dst_h, white_ = hdr_.white() > 0 ? hdr_.white() : white_);
    const bool same = !hdr && dst_w == width_ && dst_h == height_;
    if (!hdr && (same || !scaler_.draw(gpu_, tex.Get(), width_, height_, dst, dst_w, dst_h))) {
      D3D11_BOX box{0, 0, 0, (UINT)std::min({dst_w, width_, (int)sd.Width}), (UINT)std::min({dst_h, height_, (int)sd.Height}), 1};
      gpu_->context->CopySubresourceRegion(dst, 0, 0, 0, 0, tex.Get(), 0, &box);
    }
  }
  if (put) ++frames_;
  newest.Reset();

  // The window was resized, or its screen went in or out of HDR: rebuild the pool so frames
  // aren't cropped and have the right kind of pixels.
  if (width_ != pool_w_ || height_ != pool_h_ || format() != pool_format_) {
    pool_w_ = width_;
    pool_h_ = height_;
    pool_format_ = format();
    pool_->Recreate(rt_device_.Get(), pool_format_, 2, {pool_w_, pool_h_});
  }
  return put;
}

}  // namespace gl
