#pragma once
#include "d3d.h"

namespace gl {

// Draws one texture into another of a different size on the GPU (bilinear),
// keeping the picture's shape: bars fill any leftover space. Used to record
// a 1440p game at 1080p or 720p without cropping it.
class GpuScaler {
 public:
  // Call with gpu->lock held. False if the GPU path couldn't be set up.
  bool draw(GpuDevice* gpu, ID3D11Texture2D* src, int src_w, int src_h, ID3D11Texture2D* dst, int dst_w, int dst_h);
  bool failed() const { return failed_; }

 private:
  bool init(GpuDevice* gpu);
  bool failed_ = false, ready_ = false;
  ComPtr<ID3D11VertexShader> vs_;
  ComPtr<ID3D11PixelShader> ps_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11RasterizerState> raster_;  // scissor on: only the fitted rectangle is drawn
  ComPtr<ID3D11Texture2D> copy_;       // the source, readable by shaders
  ComPtr<ID3D11ShaderResourceView> srv_;
  ComPtr<ID3D11RenderTargetView> rtv_;
  ID3D11Texture2D* rtv_for_ = nullptr;
  UINT copy_w_ = 0, copy_h_ = 0;
  DXGI_FORMAT copy_fmt_ = DXGI_FORMAT_UNKNOWN;
};

}  // namespace gl
