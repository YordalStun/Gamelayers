#include "scaler.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cstring>
#include "gl/log.h"

namespace gl {

namespace {
const char kShader[] = R"(
Texture2D tex : register(t0);
SamplerState smp : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs_main(uint id : SV_VertexID) {
  V v;
  v.uv = float2((id << 1) & 2, id & 2);
  v.pos = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
  return v;
}
float4 ps_main(V v) : SV_Target { return float4(tex.Sample(smp, v.uv).rgb, 1); }

// An HDR screen's picture: light itself instead of screen values, where 1 is 80 nits and ordinary
// white is `white`. Everything up to 80% of ordinary white comes out exactly as on a normal screen.
// What's brighter (the sun, spells, lamps) is eased into the space above instead of being cut off,
// with its colour kept: all three channels are dimmed by the same amount.
cbuffer Hdr : register(b0) { float white; float3 unused; };
float4 ps_hdr(V v) : SV_Target {
  float3 c = max(tex.Sample(smp, v.uv).rgb, 0) / white;
  float m = max(c.r, max(c.g, c.b));
  if (m > 0.8) c *= (0.8 + 0.2 * (1 - pow(1 + (m - 0.8) / 0.2, -1.5))) / m;
  c = saturate(c);
  return float4(c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055, 1);
}
)";

using CompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT,
                                   UINT, ID3DBlob**, ID3DBlob**);

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
  static CompileFn fn = [] {
    HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
    return m ? reinterpret_cast<CompileFn>(GetProcAddress(m, "D3DCompile")) : nullptr;
  }();
  if (!fn) return nullptr;
  ComPtr<ID3DBlob> code, errs;
  if (FAILED(fn(kShader, sizeof kShader - 1, "scaler", nullptr, nullptr, entry, target, 0, 0, &code, &errs))) {
    if (errs) log_warn("scaler: {}", std::string((const char*)errs->GetBufferPointer(), errs->GetBufferSize()));
    return nullptr;
  }
  return code;
}
}  // namespace

bool GpuScaler::init(GpuDevice* gpu) {
  auto vs = compile("vs_main", "vs_4_0");
  auto ps = compile("ps_main", "ps_4_0"), hdr = compile("ps_hdr", "ps_4_0");
  if (!vs || !ps || !hdr) return false;
  if (FAILED(gpu->device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vs_))) return false;
  if (FAILED(gpu->device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &ps_))) return false;
  if (FAILED(gpu->device->CreatePixelShader(hdr->GetBufferPointer(), hdr->GetBufferSize(), nullptr, &ps_hdr_))) return false;
  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = 16;
  bd.Usage = D3D11_USAGE_DEFAULT;
  bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  if (FAILED(gpu->device->CreateBuffer(&bd, nullptr, &hdr_))) return false;
  D3D11_SAMPLER_DESC sd{};
  sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  sd.MaxLOD = D3D11_FLOAT32_MAX;
  if (FAILED(gpu->device->CreateSamplerState(&sd, &sampler_))) return false;
  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = TRUE;
  rd.ScissorEnable = TRUE;
  return SUCCEEDED(gpu->device->CreateRasterizerState(&rd, &raster_));
}

bool GpuScaler::prepare(GpuDevice* gpu) {
  if (failed_) return false;
  if (ready_) return true;
  ready_ = init(gpu);
  if (!ready_) {
    failed_ = true;
    log_warn("scaler: the GPU can't scale here; recording at the game's own size");
    return false;
  }
  log_info("scaler: ready");
  return true;
}

bool GpuScaler::draw(GpuDevice* gpu, ID3D11Texture2D* src, int src_w, int src_h, ID3D11Texture2D* dst, int dst_w, int dst_h, float hdr_white) {
  if (!prepare(gpu)) return false;
  D3D11_TEXTURE2D_DESC sd{};
  src->GetDesc(&sd);
  src_w = std::min<int>(src_w, (int)sd.Width);
  src_h = std::min<int>(src_h, (int)sd.Height);
  if (src_w <= 0 || src_h <= 0) return false;
  // A copy of the source that shaders can read (capture surfaces may not be).
  if (!copy_ || copy_w_ != sd.Width || copy_h_ != sd.Height || copy_fmt_ != sd.Format) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = sd.Width;
    td.Height = sd.Height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = sd.Format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_.Reset();
    srv_.Reset();
    if (FAILED(gpu->device->CreateTexture2D(&td, nullptr, &copy_)) ||
        FAILED(gpu->device->CreateShaderResourceView(copy_.Get(), nullptr, &srv_))) {
      failed_ = true;
      log_warn("scaler: can't make a copy texture");
      return false;
    }
    copy_w_ = sd.Width;
    copy_h_ = sd.Height;
    copy_fmt_ = sd.Format;
  }
  if (rtv_for_ != dst) {
    rtv_.Reset();
    if (FAILED(gpu->device->CreateRenderTargetView(dst, nullptr, &rtv_))) { failed_ = true; return false; }
    rtv_for_ = dst;
  }
  auto* ctx = gpu->context.Get();
  ctx->CopyResource(copy_.Get(), src);

  // Fit the picture, keeping its shape.
  float vw = (float)dst_w, vh = (float)dst_w * src_h / src_w;
  if (vh > dst_h) { vh = (float)dst_h; vw = (float)dst_h * src_w / src_h; }
  const float black[4] = {0, 0, 0, 1};
  if (vw < dst_w - 1 || vh < dst_h - 1) ctx->ClearRenderTargetView(rtv_.Get(), black);
  D3D11_VIEWPORT vp{(dst_w - vw) / 2, (dst_h - vh) / 2, vw, vh, 0, 1};
  // Only the captured part of the copy counts (the pool can be larger than the window):
  // stretch the viewport so that part lands on the fitted rectangle, and scissor the rest.
  const float sx = (float)copy_w_ / src_w, sy = (float)copy_h_ / src_h;
  vp.Width = vw * sx;
  vp.Height = vh * sy;
  D3D11_RECT sc{(LONG)((dst_w - vw) / 2), (LONG)((dst_h - vh) / 2), (LONG)((dst_w + vw) / 2 + 0.5f), (LONG)((dst_h + vh) / 2 + 0.5f)};

  ID3D11RenderTargetView* rtv = rtv_.Get();
  ctx->OMSetRenderTargets(1, &rtv, nullptr);
  ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
  ctx->RSSetViewports(1, &vp);
  ctx->RSSetScissorRects(1, &sc);
  ctx->RSSetState(raster_.Get());
  ctx->IASetInputLayout(nullptr);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  ctx->VSSetShader(vs_.Get(), nullptr, 0);
  ctx->PSSetShader(hdr_white > 0 ? ps_hdr_.Get() : ps_.Get(), nullptr, 0);
  if (hdr_white > 0) {
    if (hdr_white != hdr_white_) {
      const float v[4] = {hdr_white, 0, 0, 0};
      ctx->UpdateSubresource(hdr_.Get(), 0, nullptr, v, 0, 0);
      hdr_white_ = hdr_white;
    }
    ID3D11Buffer* b = hdr_.Get();
    ctx->PSSetConstantBuffers(0, 1, &b);
  }
  ID3D11ShaderResourceView* srv = srv_.Get();
  ctx->PSSetShaderResources(0, 1, &srv);
  ID3D11SamplerState* smp = sampler_.Get();
  ctx->PSSetSamplers(0, 1, &smp);
  ctx->Draw(3, 0);
  ID3D11ShaderResourceView* none = nullptr;
  ctx->PSSetShaderResources(0, 1, &none);
  ID3D11RenderTargetView* no_rtv = nullptr;
  ctx->OMSetRenderTargets(1, &no_rtv, nullptr);
  return true;
}

}  // namespace gl
