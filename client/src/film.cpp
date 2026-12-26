#include "film.h"
#include <d3d11_4.h>
#include <algorithm>
#include <cmath>
#include "ffmpeg.h"
#include "gl/log.h"
#include "guard.h"
extern "C" {
#include <libswresample/swresample.h>
}

namespace gl {
namespace {

constexpr size_t kAhead = 5;  // pictures ready before they're due

std::string u8(const fs::path& p) { return narrow(p.wstring()); }

void lock_context(void* c) { static_cast<ID3D11Multithread*>(c)->Enter(); }
void unlock_context(void* c) { static_cast<ID3D11Multithread*>(c)->Leave(); }

// Can this graphics card decode it? Asked first: the processor needs a decoder set up differently.
bool card_decodes(const GpuDevice* gpu, const AVCodecParameters* p) {
  if (!gpu || !gpu->device) return false;
  ComPtr<ID3D11VideoDevice> v;
  if (FAILED(gpu->device.As(&v))) return false;
  const bool ten = p->format == AV_PIX_FMT_YUV420P10;
  static const GUID kHevcMain = {0x5b11d51b, 0x2f4c, 0x4452, {0xbc, 0xc3, 0x09, 0xf2, 0xa1, 0x16, 0x0c, 0xc0}};
  static const GUID kHevcMain10 = {0x107af0e0, 0xef1a, 0x4d19, {0xab, 0xa8, 0x67, 0xa1, 0x63, 0x07, 0x3d, 0x13}};
  static const GUID kH264 = {0x1b81be68, 0xa0c7, 0x11d3, {0xb9, 0x84, 0x00, 0xc0, 0x4f, 0x2e, 0x73, 0xc5}};
  const GUID* want = p->codec_id == AV_CODEC_ID_HEVC ? (ten ? &kHevcMain10 : &kHevcMain) : p->codec_id == AV_CODEC_ID_H264 && !ten ? &kH264 : nullptr;
  if (!want) return false;
  D3D11_VIDEO_DECODER_DESC d{*want, (UINT)p->width, (UINT)p->height, ten ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12};
  BOOL ok = FALSE;
  UINT n = 0;
  return SUCCEEDED(v->CheckVideoDecoderFormat(want, d.OutputFormat, &ok)) && ok &&
         SUCCEEDED(v->GetVideoDecoderConfigCount(&d, &n)) && n > 0;
}

AVBufferRef* share_device(const GpuDevice* gpu) {
  ComPtr<ID3D11Multithread> mt;
  if (FAILED(gpu->context.As(&mt))) return nullptr;
  AVBufferRef* ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
  if (!ref) return nullptr;
  auto* hw = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(ref->data)->hwctx);
  hw->device = gpu->device.Get();
  hw->device->AddRef();  // it lets go of it itself
  hw->lock = lock_context;
  hw->unlock = unlock_context;
  hw->lock_ctx = mt.Get();  // the clip never outlives its device
  if (av_hwdevice_ctx_init(ref) < 0) av_buffer_unref(&ref);
  return ref;
}

AVPixelFormat on_the_card(AVCodecContext*, const AVPixelFormat* f) {
  for (auto* p = f; *p != AV_PIX_FMT_NONE; ++p)
    if (*p == AV_PIX_FMT_D3D11) return *p;
  return f[0];  // FFmpeg asks again without it when the card refuses after all
}

struct Input {
  AVFormatContext* in = nullptr;
  AVCodecContext* dec = nullptr;
  AVBufferRef* hw = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* frm = av_frame_alloc();
  int stream = -1;
  ~Input() {
    av_frame_free(&frm);
    av_packet_free(&pkt);
    avcodec_free_context(&dec);
    av_buffer_unref(&hw);
    avformat_close_input(&in);
  }
  bool open(const fs::path& file, AVMediaType type, const GpuDevice* gpu, std::string* err, int threads = 0) {
    const AVCodec* codec = nullptr;
    int r = avformat_open_input(&in, u8(file).c_str(), nullptr, nullptr);
    if (r >= 0) r = avformat_find_stream_info(in, nullptr);
    if (r >= 0) r = stream = av_find_best_stream(in, type, -1, -1, &codec, 0);
    if (r < 0) { *err = av_err(r); return false; }
    const auto* par = in->streams[stream]->codecpar;
    dec = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec, par);
    dec->pkt_timebase = in->streams[stream]->time_base;
    if (type == AVMEDIA_TYPE_VIDEO) {
      if (card_decodes(gpu, par)) hw = share_device(gpu);
      if (hw) {
        dec->hw_device_ctx = av_buffer_ref(hw);
        dec->get_format = on_the_card;
        dec->extra_hw_frames = (int)kAhead + 3;
      } else {
        dec->thread_count = threads;
      }
    }
    if ((r = avcodec_open2(dec, codec, nullptr)) < 0) { *err = av_err(r); return false; }
    return true;
  }
};

}  // namespace

FilmClip::FilmClip(const GpuDevice* gpu, fs::path file, bool loop, int threads) : file_(std::move(file)), loop_(loop), threads_(threads) {
  th_ = std::thread([this, gpu] {
    guarded("playing a clip", [&] { run(gpu); });
    if (frames_ == 0) failed_ = true;
  });
}

FilmClip::~FilmClip() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  room_.notify_all();
  if (th_.joinable()) th_.join();
}

bool FilmClip::ready() const {
  std::lock_guard lk(mu_);
  return now_.f || !next_.empty();
}

FilmClip::Frame FilmClip::at(int64_t index, int64_t* which) {
  std::unique_lock lk(mu_);
  bool moved = false;
  while (!next_.empty() && (next_.front().index <= index || !now_.f)) {
    now_ = std::move(next_.front());
    next_.pop_front();
    moved = true;
  }
  if (which) *which = now_.index;
  Frame f = now_.f;
  lk.unlock();
  if (moved) room_.notify_all();
  return f;
}

bool FilmClip::put(Frame f, int64_t index) {
  std::unique_lock lk(mu_);
  room_.wait(lk, [&] { return stop_ || next_.size() < kAhead; });
  if (stop_) return false;
  next_.push_back({std::move(f), index});
  return true;
}

void FilmClip::run(const GpuDevice* gpu) {
  Input v;
  std::string err;
  if (!v.open(file_, AVMEDIA_TYPE_VIDEO, gpu, &err, threads_)) {
    log_warn("film: {} can't be played: {}", narrow(file_.filename().wstring()), err);
    return;
  }
  const AVStream* st = v.in->streams[v.stream];
  if (st->avg_frame_rate.num > 0) fps_ = av_q2d(st->avg_frame_rate);
  int64_t count = st->nb_frames;
  if (count <= 0) count = std::llround(v.in->duration / (double)AV_TIME_BASE * fps_);
  frames_ = std::max<int64_t>(1, count);
  int64_t index = 0;
  bool said = false;
  while (!stop_) {
    bool end = false;
    while (!stop_ && !end) {
      int r = av_read_frame(v.in, v.pkt);
      if (r < 0) {
        avcodec_send_packet(v.dec, nullptr);
      } else {
        if (v.pkt->stream_index == v.stream) avcodec_send_packet(v.dec, v.pkt);
        const bool ours = v.pkt->stream_index == v.stream;
        av_packet_unref(v.pkt);
        if (!ours) continue;
      }
      while (!stop_) {
        const int g = avcodec_receive_frame(v.dec, v.frm);
        if (g == AVERROR_EOF) { end = true; break; }
        if (g == AVERROR(EAGAIN)) break;
        if (g < 0) { log_warn("film: {}: {}", narrow(file_.filename().wstring()), av_err(g)); break; }
        if (!said) {
          said = true;
          log_info("film: {} {}x{}, {} frames, decoded by the {}", narrow(file_.filename().wstring()), v.frm->width, v.frm->height,
                   (long long)frames_, v.frm->format == AV_PIX_FMT_D3D11 ? "graphics card" : "processor");
        }
        AVFrame* f = av_frame_alloc();
        av_frame_move_ref(f, v.frm);
        if (!put(Frame(f, [](AVFrame* p) { av_frame_free(&p); }), index++)) return;
      }
      if (r < 0 && !end) end = true;
    }
    if (!loop_ || index == 0) return;
    index = (index + frames_ - 1) / frames_ * frames_;  // the next round starts where this one should have ended
    avcodec_flush_buffers(v.dec);
    if (av_seek_frame(v.in, v.stream, 0, AVSEEK_FLAG_BACKWARD) < 0) return;
  }
}

bool decode_sound(const fs::path& file, std::vector<float>* pcm) {
  pcm->clear();
  Input a;
  std::string err;
  if (!a.open(file, AVMEDIA_TYPE_AUDIO, nullptr, &err)) {
    log_warn("sound: {} can't be played: {}", narrow(file.filename().wstring()), err);
    return false;
  }
  SwrContext* swr = nullptr;
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  auto take = [&](const AVFrame* f) {
    if (!swr && f && (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_FLT, 48000, &f->ch_layout, (AVSampleFormat)f->format, f->sample_rate, 0, nullptr) < 0 ||
                      swr_init(swr) < 0)) {
      swr_free(&swr);
      return;
    }
    if (!swr) return;
    const int room = swr_get_out_samples(swr, f ? f->nb_samples : 0);
    if (room <= 0) return;
    const size_t was = pcm->size();
    pcm->resize(was + (size_t)room * 2);
    uint8_t* out = reinterpret_cast<uint8_t*>(pcm->data() + was);
    const int n = swr_convert(swr, &out, room, f ? const_cast<const uint8_t**>(f->extended_data) : nullptr, f ? f->nb_samples : 0);
    pcm->resize(was + (size_t)std::max(0, n) * 2);
  };
  auto drain = [&] {
    while (avcodec_receive_frame(a.dec, a.frm) >= 0) {
      take(a.frm);
      av_frame_unref(a.frm);
    }
  };
  while (av_read_frame(a.in, a.pkt) >= 0) {
    if (a.pkt->stream_index == a.stream && avcodec_send_packet(a.dec, a.pkt) >= 0) drain();
    av_packet_unref(a.pkt);
  }
  avcodec_send_packet(a.dec, nullptr);
  drain();
  take(nullptr);
  swr_free(&swr);
  return !pcm->empty();
}

}  // namespace gl
