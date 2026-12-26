#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <vector>
#include "d3d.h"
#include "film.h"
#include "ui/gfx.h"

struct SwsContext;

namespace gl::ui {

// A window drawn by the graphics card: film pictures underneath, everything else with Direct2D on top.
class Stage {
 public:
  ~Stage() { destroy(); }
  bool create(HWND hwnd);
  void destroy();
  bool ok() const { return dc_ != nullptr; }
  bool complete() const { return SUCCEEDED(trouble_); }  // everything so far was really drawn (for the tests)
  bool resize();                               // to the window's size now
  UINT width() const { return w_; }            // in pixels
  UINT height() const { return h_; }
  float scale() const { return dpi_ / 96.f; }  // pixels for each unit things are drawn in
  const GpuDevice* gpu() const { return &gpu_; }
  ID2D1DeviceContext* dc() { return dc_.Get(); }

  bool begin();                                // draw on the window
  bool present(const fs::path& png = {});      // false: the graphics card went away, create() it again. png: also save it

  // A film picture, ready to draw over the whole window: cropped to its shape, middle kept.
  struct Shot {
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11VideoProcessorOutputView> view;
    ComPtr<ID2D1Bitmap1> bmp;
    UINT w = 0, h = 0, for_w = 0, for_h = 0;   // its own size, and the window's when it was made
    D2D1_RECT_F part{};                        // of bmp, when it wasn't cut to size already
    FilmClip::Frame from;                      // what it shows
  };
  bool convert(FilmClip::Frame f, Shot* s);
  void draw(const Shot& s, float opacity);

  // A see-through layer as large as the window.
  ComPtr<ID2D1Bitmap1> layer();
  void draw_on(ID2D1Bitmap1* layer);           // begin(), but on a layer; end with done()
  void done();
  void draw_layer(ID2D1Bitmap1* layer, float opacity, const float* m3x3 = nullptr);  // m3x3: seen from another place

 private:
  bool save_png(const fs::path& file);
  void ended(HRESULT hr, const char* what);
  HRESULT trouble_ = S_OK;
  bool by_card(AVFrame* f, Shot* s);
  bool by_processor(AVFrame* f, Shot* s);
  bool texture(UINT w, UINT h, UINT bind, Shot* s);

  HWND hwnd_ = nullptr;
  GpuDevice gpu_;
  ComPtr<IDXGISwapChain1> chain_;
  ComPtr<ID2D1Device> d2d_;
  ComPtr<ID2D1DeviceContext> dc_;
  ComPtr<ID2D1Bitmap1> target_;
  ComPtr<ID3D11VideoDevice> vdev_;
  ComPtr<ID3D11VideoContext> vctx_;
  ComPtr<ID3D11VideoProcessorEnumerator> venum_;
  ComPtr<ID3D11VideoProcessor> vproc_;
  UINT vin_w_ = 0, vin_h_ = 0, vout_w_ = 0, vout_h_ = 0;
  bool card_failed_ = false;
  SwsContext* sws_ = nullptr;
  std::vector<uint8_t> rgb_;
  UINT w_ = 0, h_ = 0;
  float dpi_ = 96;
};

}  // namespace gl::ui
