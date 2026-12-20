#include "multicam.h"
#include <algorithm>
#include "ffmpeg.h"
#include "gl/log.h"

namespace gl {
namespace {
std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}
constexpr int kOutH = 720, kOutFps = 30, kOutKbps = 2500;

struct Ctx {
  AVFormatContext* in = nullptr;
  AVFormatContext* out = nullptr;
  AVCodecContext* dec = nullptr;
  AVCodecContext* enc = nullptr;
  SwsContext* sws = nullptr;
  AVFrame* frame = nullptr;
  AVFrame* scaled = nullptr;
  AVPacket* pkt = nullptr;
  ~Ctx() {
    if (in) avformat_close_input(&in);
    if (out) { if (out->pb) avio_closep(&out->pb); avformat_free_context(out); }
    avcodec_free_context(&dec);
    avcodec_free_context(&enc);
    if (sws) sws_freeContext(sws);
    av_frame_free(&frame);
    av_frame_free(&scaled);
    av_packet_free(&pkt);
  }
};

AVCodecContext* open_encoder(int w, int h) {
  for (const char* name : {"h264_nvenc", "h264_mf"}) {
    const AVCodec* c = avcodec_find_encoder_by_name(name);
    if (!c) continue;
    AVCodecContext* e = avcodec_alloc_context3(c);
    e->width = w;
    e->height = h;
    e->pix_fmt = AV_PIX_FMT_NV12;
    e->time_base = {1, kOutFps};
    e->framerate = {kOutFps, 1};
    e->gop_size = kOutFps * 2;
    e->max_b_frames = 0;
    e->bit_rate = kOutKbps * 1000LL;
    e->rc_max_rate = e->bit_rate * 3 / 2;
    e->rc_buffer_size = (int)(e->bit_rate * 2);
    e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (std::string(name) == "h264_nvenc") {
      av_opt_set(e->priv_data, "preset", "p5", 0);
      av_opt_set(e->priv_data, "rc", "vbr", 0);
    } else {
      av_opt_set(e->priv_data, "rate_control", "cbr", 0);
      av_opt_set_int(e->priv_data, "hw_encoding", 1, 0);
    }
    if (avcodec_open2(e, c, nullptr) == 0) { log_info("multicam: encoding with {}", name); return e; }
    avcodec_free_context(&e);
  }
  return nullptr;
}
}  // namespace

bool make_multicam_copy(const fs::path& src, const fs::path& dst, const std::atomic<bool>& cancel,
                        const std::function<void(double)>& progress, std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  Ctx x;
  int r = avformat_open_input(&x.in, u8(src).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open: " + av_err(r));
  avformat_find_stream_info(x.in, nullptr);
  int vi = av_find_best_stream(x.in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  int ai = av_find_best_stream(x.in, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);  // first audio = full mix
  if (vi < 0) return fail("no video in the recording");
  AVStream* vs = x.in->streams[vi];
  const AVCodec* dc = avcodec_find_decoder(vs->codecpar->codec_id);
  if (!dc) return fail(std::string("no decoder for ") + avcodec_get_name(vs->codecpar->codec_id));
  x.dec = avcodec_alloc_context3(dc);
  avcodec_parameters_to_context(x.dec, vs->codecpar);
  x.dec->thread_count = 0;  // all cores
  x.dec->pkt_timebase = vs->time_base;
  if ((r = avcodec_open2(x.dec, dc, nullptr)) < 0) return fail("decoder: " + av_err(r));

  const int out_h = std::min(kOutH, x.dec->height) & ~1;
  const int out_w = (int)((int64_t)x.dec->width * out_h / std::max(1, x.dec->height)) & ~1;
  x.enc = open_encoder(out_w, out_h);
  if (!x.enc) return fail("no H.264 encoder available");

  const fs::path tmp = fs::path(dst.wstring() + L".part");
  avformat_alloc_output_context2(&x.out, nullptr, "mp4", u8(tmp).c_str());
  if (!x.out) return fail("mp4 context");
  AVStream* ov = avformat_new_stream(x.out, nullptr);
  avcodec_parameters_from_context(ov->codecpar, x.enc);
  ov->time_base = x.enc->time_base;
  int oa = -1;
  if (ai >= 0) {
    AVStream* as = avformat_new_stream(x.out, nullptr);
    avcodec_parameters_copy(as->codecpar, x.in->streams[ai]->codecpar);
    as->codecpar->codec_tag = 0;
    as->time_base = x.in->streams[ai]->time_base;
    oa = as->index;
  }
  if ((r = avio_open(&x.out->pb, u8(tmp).c_str(), AVIO_FLAG_WRITE)) < 0) return fail("write: " + av_err(r));
  AVDictionary* opts = nullptr;
  av_dict_set(&opts, "movflags", "+faststart", 0);
  r = avformat_write_header(x.out, &opts);
  av_dict_free(&opts);
  if (r < 0) return fail("mp4 header: " + av_err(r));

  x.frame = av_frame_alloc();
  x.scaled = av_frame_alloc();
  x.scaled->format = AV_PIX_FMT_NV12;
  x.scaled->width = out_w;
  x.scaled->height = out_h;
  av_frame_get_buffer(x.scaled, 32);
  x.pkt = av_packet_alloc();
  AVPacket* opkt = av_packet_alloc();
  const double total_s = x.in->duration > 0 ? x.in->duration / (double)AV_TIME_BASE : 0;
  int64_t last_out = -1;
  bool ok = true;

  auto write_encoded = [&] {
    while (avcodec_receive_packet(x.enc, opkt) == 0) {
      av_packet_rescale_ts(opkt, x.enc->time_base, ov->time_base);
      opkt->stream_index = ov->index;
      if (av_interleaved_write_frame(x.out, opkt) < 0) ok = false;
    }
  };
  auto take_frames = [&] {
    while (avcodec_receive_frame(x.dec, x.frame) == 0) {
      const int64_t ts = x.frame->best_effort_timestamp;
      if (ts != AV_NOPTS_VALUE) {
        // 60 fps -> 30 fps: keep the first frame that lands in each output slot.
        const int64_t out_pts = av_rescale_q(ts - std::max<int64_t>(0, vs->start_time == AV_NOPTS_VALUE ? 0 : vs->start_time),
                                             vs->time_base, x.enc->time_base);
        if (out_pts > last_out) {
          x.sws = sws_getCachedContext(x.sws, x.frame->width, x.frame->height, (AVPixelFormat)x.frame->format, out_w, out_h,
                                       AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr, nullptr, nullptr);
          av_frame_make_writable(x.scaled);
          sws_scale(x.sws, x.frame->data, x.frame->linesize, 0, x.frame->height, x.scaled->data, x.scaled->linesize);
          x.scaled->pts = out_pts;
          if (avcodec_send_frame(x.enc, x.scaled) == 0) write_encoded();
          last_out = out_pts;
          if (progress && total_s > 0) progress(std::min(1.0, out_pts / (double)kOutFps / total_s));
        }
      }
      av_frame_unref(x.frame);
    }
  };

  while (ok && !cancel && av_read_frame(x.in, x.pkt) >= 0) {
    if (x.pkt->stream_index == vi) {
      if (avcodec_send_packet(x.dec, x.pkt) == 0) take_frames();
    } else if (x.pkt->stream_index == ai && oa >= 0) {
      av_packet_rescale_ts(x.pkt, x.in->streams[ai]->time_base, x.out->streams[oa]->time_base);
      x.pkt->stream_index = oa;
      x.pkt->pos = -1;
      if (av_interleaved_write_frame(x.out, x.pkt) < 0) ok = false;
    }
    av_packet_unref(x.pkt);
  }
  if (ok && !cancel) {
    avcodec_send_packet(x.dec, nullptr);
    take_frames();
    avcodec_send_frame(x.enc, nullptr);
    write_encoded();
    ok = av_write_trailer(x.out) >= 0;
  }
  av_packet_free(&opkt);
  avio_closep(&x.out->pb);
  std::error_code ec;
  if (cancel || !ok) {
    fs::remove(tmp, ec);
    return fail(cancel ? "stopped: a game started" : "encoding failed");
  }
  fs::rename(tmp, dst, ec);
  if (ec) return fail("rename: " + ec.message());
  return true;
}

}  // namespace gl
