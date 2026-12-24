#include "ui/stage.h"
#include "ui/gfx.h"
#include <d2d1_1helper.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "ffmpeg.h"
#include "gl/log.h"

namespace gl::ui {

bool Stage::create(HWND hwnd) {
  destroy();
  hwnd_ = hwnd;
  if (!gpu_.create(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY))) return false;
  ComPtr<IDXGIDevice1> dxgi;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIFactory2> factory;
  ComPtr<ID2D1Factory1> d2df;
  RECT rc;
  GetClientRect(hwnd, &rc);
  w_ = (UINT)std::max<LONG>(1, rc.right);
  h_ = (UINT)std::max<LONG>(1, rc.bottom);
  DXGI_SWAP_CHAIN_DESC1 d{};
  d.Width = w_;
  d.Height = h_;
  d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  d.SampleDesc.Count = 1;
  d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  d.BufferCount = 2;
  d.Scaling = DXGI_SCALING_STRETCH;
  d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  HRESULT hr = gpu_.device.As(&dxgi);
  if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(&adapter);
  if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) {
    hr = factory->CreateSwapChainForHwnd(gpu_.device.Get(), hwnd, &d, nullptr, nullptr, &chain_);
    if (FAILED(hr)) {
      d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
      hr = factory->CreateSwapChainForHwnd(gpu_.device.Get(), hwnd, &d, nullptr, nullptr, &chain_);
    }
  }
  if (SUCCEEDED(hr)) {
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    // The app's own factory, not a second one: shapes from one can't be drawn by the other, and then
    // Direct2D leaves out everything that comes after them.
    hr = d2d() ? d2d()->QueryInterface(IID_PPV_ARGS(&d2df)) : E_FAIL;
  }
  if (SUCCEEDED(hr)) hr = d2df->CreateDevice(dxgi.Get(), &d2d_);
  if (SUCCEEDED(hr)) hr = d2d_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_);
  if (FAILED(hr)) {
    log_warn("stage: can't draw on this window (0x{:08X})", (unsigned)hr);
    destroy();
    return false;
  }
  dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  if (FAILED(gpu_.device.As(&vdev_)) || FAILED(gpu_.context.As(&vctx_))) vdev_.Reset(), vctx_.Reset();
  return resize();
}

void Stage::destroy() {
  target_.Reset();
  dc_.Reset();
  d2d_.Reset();
  vproc_.Reset();
  venum_.Reset();
  vctx_.Reset();
  vdev_.Reset();
  chain_.Reset();
  if (gpu_.context) {
    gpu_.context->ClearState();
    gpu_.context->Flush();
  }
  gpu_.context.Reset();
  gpu_.device.Reset();
  sws_freeContext(sws_);
  sws_ = nullptr;
  card_failed_ = false;
  vin_w_ = vin_h_ = vout_w_ = vout_h_ = 0;
}

bool Stage::resize() {
  if (!dc_) return false;
  RECT rc;
  GetClientRect(hwnd_, &rc);
  if (rc.right <= 0 || rc.bottom <= 0) return false;  // minimised: keep what's there
  const float dpi = (float)GetDpiForWindow(hwnd_);
  const bool same = target_ && w_ == (UINT)rc.right && h_ == (UINT)rc.bottom && dpi == dpi_;
  if (same) return true;
  dpi_ = dpi;
  w_ = (UINT)rc.right;
  h_ = (UINT)rc.bottom;
  dc_->SetTarget(nullptr);
  target_.Reset();
  if (FAILED(chain_->ResizeBuffers(0, w_, h_, DXGI_FORMAT_UNKNOWN, 0))) return false;
  ComPtr<IDXGISurface> back;
  if (FAILED(chain_->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
  const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dpi_, dpi_);
  return SUCCEEDED(dc_->CreateBitmapFromDxgiSurface(back.Get(), &p, &target_));
}

bool Stage::begin() {
  if (!dc_ || !target_) return false;
  dc_->SetTarget(target_.Get());
  dc_->SetDpi(dpi_, dpi_);
  dc_->BeginDraw();
  dc_->SetTransform(D2D1::Matrix3x2F::Identity());
  return true;
}

void Stage::ended(HRESULT hr, const char* what) {
  if (SUCCEEDED(hr) || hr == (HRESULT)D2DERR_RECREATE_TARGET) return;
  if (SUCCEEDED(trouble_)) log_error("stage: drawing {} went wrong (0x{:08X}), part of it is missing", what, (unsigned)hr);
  trouble_ = hr;
}

bool Stage::present(const fs::path& png) {
  HRESULT hr = dc_->EndDraw();
  ended(hr, "the window");
  if (!png.empty() && (FAILED(hr) || !save_png(png))) log_warn("stage: {} wasn't saved", narrow(png.filename().wstring()));
  if (SUCCEEDED(hr)) hr = chain_->Present(0, 0);
  if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == (HRESULT)D2DERR_RECREATE_TARGET) {
    log_warn("stage: the graphics card was reset (0x{:08X})", (unsigned)hr);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------- film pictures

bool Stage::texture(UINT w, UINT h, UINT bind, Shot* s) {
  if (s->tex && s->w == w && s->h == h) return true;
  *s = {};
  D3D11_TEXTURE2D_DESC d{};
  d.Width = w;
  d.Height = h;
  d.MipLevels = d.ArraySize = 1;
  d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  d.SampleDesc.Count = 1;
  d.BindFlags = bind;
  ComPtr<IDXGISurface> surf;
  if (FAILED(gpu_.device->CreateTexture2D(&d, nullptr, &s->tex)) || FAILED(s->tex.As(&surf))) { *s = {}; return false; }
  const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
  if (FAILED(dc_->CreateBitmapFromDxgiSurface(surf.Get(), &p, &s->bmp))) { *s = {}; return false; }
  s->w = w;
  s->h = h;
  return true;
}

// The part of a w x h picture that fills the window.
static D2D1_RECT_F covering(float w, float h, float ww, float wh) {
  float pw = w, ph = w * wh / ww;
  if (ph > h) { ph = h; pw = h * ww / wh; }
  return {(w - pw) / 2, (h - ph) / 2, (w + pw) / 2, (h + ph) / 2};
}

bool Stage::convert(FilmClip::Frame f, Shot* s) {
  if (!f || !dc_) return false;
  if (s->from == f && s->bmp && s->for_w == w_ && s->for_h == h_) return true;
  bool ok = false;
  if (f->format == AV_PIX_FMT_D3D11) {
    ok = !card_failed_ && by_card(f.get(), s);
    if (!ok) {
      if (!card_failed_) log_warn("stage: the graphics card can't show its own pictures, the processor helps");
      card_failed_ = true;
      AVFrame* plain = av_frame_alloc();
      ok = av_hwframe_transfer_data(plain, f.get(), 0) >= 0 && by_processor(plain, s);
      av_frame_free(&plain);
    }
  } else {
    ok = by_processor(f.get(), s);
  }
  if (ok) {
    s->from = f;
    s->for_w = w_;
    s->for_h = h_;
  }
  return ok;
}

bool Stage::by_card(AVFrame* f, Shot* s) {
  if (!vdev_ || !vctx_) return false;
  const UINT iw = (UINT)f->width, ih = (UINT)f->height;
  const auto part = covering((float)iw, (float)ih, (float)w_, (float)h_);
  // A film larger than the window: cards shrink that roughly, and fine leaves would flicker. So the card leaves it up to
  // twice as large as the window, and draw() does the rest with a proper filter.
  const float over = std::clamp((part.right - part.left) / std::max(1.f, (float)w_), 1.f, 2.f);
  const UINT ow = over < 1.1f ? w_ : (UINT)std::lround(w_ * over), oh = over < 1.1f ? h_ : (UINT)std::lround(h_ * over);
  if (!vproc_ || iw != vin_w_ || ih != vin_h_ || ow != vout_w_ || oh != vout_h_) {
    vproc_.Reset();
    venum_.Reset();
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC d{};
    d.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    d.InputFrameRate = d.OutputFrameRate = {30, 1};
    d.InputWidth = iw;
    d.InputHeight = ih;
    d.OutputWidth = ow;
    d.OutputHeight = oh;
    d.Usage = D3D11_VIDEO_USAGE_OPTIMAL_QUALITY;
    if (FAILED(vdev_->CreateVideoProcessorEnumerator(&d, &venum_)) || FAILED(vdev_->CreateVideoProcessor(venum_.Get(), 0, &vproc_))) return false;
    vin_w_ = iw;
    vin_h_ = ih;
    vout_w_ = ow;
    vout_h_ = oh;
    vctx_->VideoProcessorSetStreamAutoProcessingMode(vproc_.Get(), 0, FALSE);
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE in{}, out{};
    in.YCbCr_Matrix = 1;  // BT.709
    in.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    out.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
    vctx_->VideoProcessorSetStreamColorSpace(vproc_.Get(), 0, &in);
    vctx_->VideoProcessorSetOutputColorSpace(vproc_.Get(), &out);
  }
  if (s->part.right > 0) *s = {};  // it was one from the processor
  if (!texture(ow, oh, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, s)) return false;
  if (!s->view) {
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC od{};
    od.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    if (FAILED(vdev_->CreateVideoProcessorOutputView(s->tex.Get(), venum_.Get(), &od, &s->view))) return false;
  }
  D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC id{};
  id.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
  id.Texture2D.ArraySlice = (UINT)(intptr_t)f->data[1];
  ComPtr<ID3D11VideoProcessorInputView> iv;
  if (FAILED(vdev_->CreateVideoProcessorInputView(reinterpret_cast<ID3D11Texture2D*>(f->data[0]), venum_.Get(), &id, &iv))) return false;
  const RECT src{std::lround(part.left), std::lround(part.top), std::lround(part.right), std::lround(part.bottom)}, dst{0, 0, (LONG)ow, (LONG)oh};
  vctx_->VideoProcessorSetStreamSourceRect(vproc_.Get(), 0, TRUE, &src);
  vctx_->VideoProcessorSetStreamDestRect(vproc_.Get(), 0, TRUE, &dst);
  vctx_->VideoProcessorSetOutputTargetRect(vproc_.Get(), TRUE, &dst);
  D3D11_VIDEO_PROCESSOR_STREAM st{};
  st.Enable = TRUE;
  st.pInputSurface = iv.Get();
  return SUCCEEDED(vctx_->VideoProcessorBlt(vproc_.Get(), s->view.Get(), 0, 1, &st));
}

bool Stage::by_processor(AVFrame* f, Shot* s) {
  // Not larger than needed: the processor does this one by one, 30 times a second.
  const auto part = covering((float)f->width, (float)f->height, (float)w_, (float)h_);
  const float k = std::min(1.f, (float)w_ / std::max(1.f, part.right - part.left));
  const int w = std::max(2, (int)std::lround(f->width * k) & ~1), h = std::max(2, (int)std::lround(f->height * k) & ~1);
  sws_ = sws_getCachedContext(sws_, f->width, f->height, (AVPixelFormat)f->format, w, h, AV_PIX_FMT_BGRA,
                              k < 1 ? SWS_BILINEAR : SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
  if (!sws_) return false;
  const int* bt709 = sws_getCoefficients(SWS_CS_ITU709);
  sws_setColorspaceDetails(sws_, bt709, 0, bt709, 1, 0, 1 << 16, 1 << 16);
  rgb_.resize((size_t)w * h * 4);
  uint8_t* data[4] = {rgb_.data()};
  int line[4] = {w * 4};
  if (sws_scale(sws_, f->data, f->linesize, 0, f->height, data, line) <= 0) return false;
  if (s->view || s->part.right <= 0) *s = {};
  if (!texture((UINT)w, (UINT)h, D3D11_BIND_SHADER_RESOURCE, s)) return false;
  gpu_.context->UpdateSubresource(s->tex.Get(), 0, nullptr, rgb_.data(), (UINT)w * 4, 0);
  s->part = {part.left * k, part.top * k, part.right * k, part.bottom * k};
  return true;
}

void Stage::draw(const Shot& s, float opacity) {
  if (!s.bmp || opacity <= 0) return;
  const D2D1_RECT_F all{0, 0, w_ / scale(), h_ / scale()};
  dc_->DrawBitmap(s.bmp.Get(), &all, opacity, s.view && s.w > w_ ? D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC : D2D1_INTERPOLATION_MODE_LINEAR,
                  s.part.right > 0 ? &s.part : nullptr, nullptr);
}

// ---------------------------------------------------------------- layers

ComPtr<ID2D1Bitmap1> Stage::layer() {
  ComPtr<ID2D1Bitmap1> b;
  const auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi_, dpi_);
  if (dc_) dc_->CreateBitmap({w_, h_}, nullptr, 0, &p, &b);
  return b;
}

void Stage::draw_on(ID2D1Bitmap1* layer) {
  dc_->SetTarget(layer);
  dc_->SetDpi(dpi_, dpi_);
  dc_->BeginDraw();
  dc_->SetTransform(D2D1::Matrix3x2F::Identity());
  dc_->Clear(D2D1::ColorF(0, 0, 0, 0));
}

void Stage::done() {
  dc_->SetTransform(D2D1::Matrix3x2F::Identity());
  ended(dc_->EndDraw(), "a page");
}

void Stage::draw_layer(ID2D1Bitmap1* layer, float opacity, const float* m) {
  if (!layer || opacity <= 0) return;
  const D2D1_RECT_F all{0, 0, w_ / scale(), h_ / scale()};
  if (!m) {
    dc_->DrawBitmap(layer, &all, opacity, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
    return;
  }
  // Columns become rows: Direct2D multiplies from the other side.
  const float cells[16] = {m[0], m[3], 0, m[6], m[1], m[4], 0, m[7], 0, 0, 1, 0, m[2], m[5], 0, m[8]};
  D2D1_MATRIX_4X4_F p;
  static_assert(sizeof(p) == sizeof(cells));
  std::memcpy(&p, cells, sizeof(p));
  dc_->DrawBitmap(layer, &all, opacity, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, &p);
}

bool Stage::save_png(const fs::path& file) {
  ComPtr<ID3D11Texture2D> back, copy;
  if (!chain_ || FAILED(chain_->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
  D3D11_TEXTURE2D_DESC d{};
  back->GetDesc(&d);
  d.Usage = D3D11_USAGE_STAGING;
  d.BindFlags = d.MiscFlags = 0;
  d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  if (FAILED(gpu_.device->CreateTexture2D(&d, nullptr, &copy))) return false;
  gpu_.context->CopyResource(copy.Get(), back.Get());
  D3D11_MAPPED_SUBRESOURCE map{};
  if (FAILED(gpu_.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;
  ComPtr<IWICImagingFactory> f;
  ComPtr<IWICBitmap> wb;
  ComPtr<IWICStream> st;
  ComPtr<IWICBitmapEncoder> enc;
  ComPtr<IWICBitmapFrameEncode> fr;
  WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
  const bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
                  SUCCEEDED(f->CreateBitmapFromMemory(d.Width, d.Height, GUID_WICPixelFormat32bppBGR, map.RowPitch, map.RowPitch * d.Height,
                                                      static_cast<BYTE*>(map.pData), &wb)) &&
                  SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
                  SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache)) &&
                  SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(d.Width, d.Height)) &&
                  SUCCEEDED(fr->SetPixelFormat(&pf)) && SUCCEEDED(fr->WriteSource(wb.Get(), nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
  gpu_.context->Unmap(copy.Get(), 0);
  return ok;
}

}  // namespace gl::ui
