#include "video_encoder.h"
#include <algorithm>
#include "gl/log.h"

namespace gl {
namespace {

void lock_cb(void* ctx) { static_cast<std::recursive_mutex*>(ctx)->lock(); }
void unlock_cb(void* ctx) { static_cast<std::recursive_mutex*>(ctx)->unlock(); }

}  // namespace

std::vector<std::string> encoder_candidates(const std::string& codec, const std::string& pref, unsigned vendor) {
  std::vector<std::string> out;
  const bool nvidia = vendor == 0x10DE;
  if (pref != "software" && nvidia) {
    if (codec == "av1") out.push_back("av1_nvenc");
    if (codec == "hevc") out.push_back("hevc_nvenc");
    out.push_back("h264_nvenc");
  }
  if (pref != "nvenc") {
    if (codec == "hevc") out.push_back("hevc_mf");
    out.push_back("h264_mf");
  }
  return out;
}

bool VideoEncoder::open(GpuDevice* gpu, const VideoSettings& in, std::string* err) {
  close();
  gpu_ = gpu;
  s_ = in;
  s_.width = std::max(2, in.width & ~1);
  s_.height = std::max(2, in.height & ~1);

  D3D11_TEXTURE2D_DESC td{};
  td.Width = s_.width;
  td.Height = s_.height;
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  if (FAILED(gpu->device->CreateTexture2D(&td, nullptr, &canvas_))) {
    if (err) *err = "could not create canvas texture";
    return false;
  }
  clear_canvas();
  pkt_ = av_packet_alloc();

  std::string last_err;
  for (const auto& name : encoder_candidates(s_.codec, s_.encoder, gpu->vendor_id)) {
    const bool hw = name.find("nvenc") != std::string::npos;
    if (try_open(name, hw, &last_err)) {
      log_info("video: {} {}x{} @{} fps, {} kb/s ({})", name, s_.width, s_.height, s_.fps, s_.kbps,
               hw ? "GPU frames" : "system memory");
      return true;
    }
    log_warn("video: {} unavailable: {}", name, last_err);
  }
  if (err) *err = "no working video encoder (" + last_err + ")";
  close();
  return false;
}

void VideoEncoder::clear_canvas() {
  if (!canvas_) return;
  ComPtr<ID3D11RenderTargetView> rtv;
  if (SUCCEEDED(gpu_->device->CreateRenderTargetView(canvas_.Get(), nullptr, &rtv))) {
    const float black[4] = {0, 0, 0, 1};
    std::lock_guard lk(gpu_->lock);
    gpu_->context->ClearRenderTargetView(rtv.Get(), black);
  }
}

bool VideoEncoder::try_open(const std::string& codec_name, bool hw, std::string* err) {
  if (ctx_) avcodec_free_context(&ctx_);
  av_buffer_unref(&frames_ref_);
  av_buffer_unref(&device_ref_);

  const AVCodec* codec = avcodec_find_encoder_by_name(codec_name.c_str());
  if (!codec) { *err = "not built in"; return false; }
  ctx_ = avcodec_alloc_context3(codec);
  ctx_->width = s_.width;
  ctx_->height = s_.height;
  ctx_->time_base = {1, s_.fps};
  ctx_->framerate = {s_.fps, 1};
  ctx_->gop_size = s_.fps * 2;
  ctx_->max_b_frames = 0;
  ctx_->bit_rate = (int64_t)s_.kbps * 1000;
  ctx_->rc_max_rate = ctx_->bit_rate * 3 / 2;
  ctx_->rc_buffer_size = (int)std::min<int64_t>(INT32_MAX, ctx_->bit_rate * 2);
  ctx_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;  // MKV and MP4 want codec headers up front
  ctx_->color_range = AVCOL_RANGE_MPEG;
  ctx_->colorspace = AVCOL_SPC_BT709;
  ctx_->color_primaries = AVCOL_PRI_BT709;
  ctx_->color_trc = AVCOL_TRC_BT709;

  if (hw) {
    device_ref_ = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    auto* dc = reinterpret_cast<AVHWDeviceContext*>(device_ref_->data);
    auto* d3d = static_cast<AVD3D11VADeviceContext*>(dc->hwctx);
    d3d->device = gpu_->device.Get();
    d3d->device->AddRef();
    d3d->lock = lock_cb;
    d3d->unlock = unlock_cb;
    d3d->lock_ctx = &gpu_->lock;
    int r = av_hwdevice_ctx_init(device_ref_);
    if (r < 0) { *err = "hw device: " + av_err(r); return false; }
    frames_ref_ = av_hwframe_ctx_alloc(device_ref_);
    auto* fc = reinterpret_cast<AVHWFramesContext*>(frames_ref_->data);
    fc->format = AV_PIX_FMT_D3D11;
    fc->sw_format = AV_PIX_FMT_BGRA;
    fc->width = s_.width;
    fc->height = s_.height;
    fc->initial_pool_size = 8;
    static_cast<AVD3D11VAFramesContext*>(fc->hwctx)->BindFlags = D3D11_BIND_RENDER_TARGET;
    r = av_hwframe_ctx_init(frames_ref_);
    if (r < 0) { *err = "hw frames: " + av_err(r); return false; }
    ctx_->pix_fmt = AV_PIX_FMT_D3D11;
    ctx_->hw_frames_ctx = av_buffer_ref(frames_ref_);
    ctx_->hw_device_ctx = av_buffer_ref(device_ref_);

    const char* preset = s_.quality == "light" ? "p2" : s_.quality == "high" ? "p6" : "p4";
    av_opt_set(ctx_->priv_data, "preset", preset, 0);
    av_opt_set(ctx_->priv_data, "tune", "hq", 0);
    av_opt_set(ctx_->priv_data, "rc", "vbr", 0);
    av_opt_set(ctx_->priv_data, "delay", "0", 0);
    if (codec_name == "h264_nvenc") av_opt_set(ctx_->priv_data, "profile", "high", 0);
  } else {
    ctx_->pix_fmt = AV_PIX_FMT_NV12;
    av_opt_set(ctx_->priv_data, "rate_control", "cbr", 0);
    av_opt_set(ctx_->priv_data, "scenario", "display_remoting", 0);
    av_opt_set_int(ctx_->priv_data, "hw_encoding", 1, 0);
  }

  int r = avcodec_open2(ctx_, codec, nullptr);
  mf_hw_ = !hw && r >= 0;  // opened with hw_encoding on
  if (r < 0 && !hw) {
    // No hardware MFT on this PC: let Media Foundation pick the software one.
    avcodec_free_context(&ctx_);
    ctx_ = avcodec_alloc_context3(codec);
    ctx_->width = s_.width; ctx_->height = s_.height;
    ctx_->time_base = {1, s_.fps}; ctx_->framerate = {s_.fps, 1};
    ctx_->gop_size = s_.fps * 2; ctx_->max_b_frames = 0;
    ctx_->bit_rate = (int64_t)s_.kbps * 1000;
    ctx_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    ctx_->pix_fmt = AV_PIX_FMT_NV12;
    av_opt_set(ctx_->priv_data, "rate_control", "cbr", 0);
    r = avcodec_open2(ctx_, codec, nullptr);
  }
  if (r < 0) { *err = av_err(r); return false; }

  hw_ = hw;
  name_ = codec_name;
  if (!hw) {
    D3D11_TEXTURE2D_DESC td{};
    canvas_->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(gpu_->device->CreateTexture2D(&td, nullptr, &staging_))) { *err = "staging texture"; return false; }
    sw_frame_ = av_frame_alloc();
    sw_frame_->format = AV_PIX_FMT_NV12;
    sw_frame_->width = s_.width;
    sw_frame_->height = s_.height;
    av_frame_get_buffer(sw_frame_, 32);
    sws_ = sws_getContext(s_.width, s_.height, AV_PIX_FMT_BGRA, s_.width, s_.height, AV_PIX_FMT_NV12,
                          SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
  }
  return true;
}

bool VideoEncoder::encode(int64_t pts, const Sink& sink) {
  if (!ctx_) return false;
  AVFrame* frame = nullptr;
  if (hw_) {
    frame = av_frame_alloc();
    int r = av_hwframe_get_buffer(frames_ref_, frame, 0);
    if (r < 0) { av_frame_free(&frame); log_warn("video: no free GPU frame: {}", av_err(r)); return false; }
    auto* tex = reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
    UINT index = (UINT)(intptr_t)frame->data[1];
    std::lock_guard lk(gpu_->lock);
    gpu_->context->CopySubresourceRegion(tex, index, 0, 0, 0, canvas_.Get(), 0, nullptr);
  } else {
    D3D11_MAPPED_SUBRESOURCE m{};
    {
      std::lock_guard lk(gpu_->lock);
      gpu_->context->CopyResource(staging_.Get(), canvas_.Get());
      if (FAILED(gpu_->context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    }
    av_frame_make_writable(sw_frame_);
    const uint8_t* src[1] = {static_cast<const uint8_t*>(m.pData)};
    int src_stride[1] = {(int)m.RowPitch};
    sws_scale(sws_, src, src_stride, 0, s_.height, sw_frame_->data, sw_frame_->linesize);
    {
      std::lock_guard lk(gpu_->lock);
      gpu_->context->Unmap(staging_.Get(), 0);
    }
    frame = av_frame_clone(sw_frame_);
  }
  frame->pts = pts;
  int r = avcodec_send_frame(ctx_, frame);
  av_frame_free(&frame);
  if (r < 0 && r != AVERROR(EAGAIN)) { log_warn("video: send_frame {}", av_err(r)); return false; }
  drain(sink);
  return true;
}

void VideoEncoder::drain(const Sink& sink) {
  while (avcodec_receive_packet(ctx_, pkt_) == 0) {
    sink(pkt_);
    av_packet_unref(pkt_);
  }
}

void VideoEncoder::flush(const Sink& sink) {
  if (!ctx_) return;
  avcodec_send_frame(ctx_, nullptr);
  drain(sink);
}

void VideoEncoder::close() {
  if (ctx_) avcodec_free_context(&ctx_);
  av_buffer_unref(&frames_ref_);
  av_buffer_unref(&device_ref_);
  av_frame_free(&sw_frame_);
  av_packet_free(&pkt_);
  if (sws_) { sws_freeContext(sws_); sws_ = nullptr; }
  staging_.Reset();
  canvas_.Reset();
  hw_ = mf_hw_ = false;
  name_.clear();
}

}  // namespace gl
