#include "multicam.h"
#include <algorithm>
#include <memory>
#include "ffmpeg.h"
#include "gl/log.h"

namespace gl {
namespace {
std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}
constexpr int kOutH = 720, kOutFps = 30, kOutKbps = 2500;

// One file of the recording, open for reading.
struct Reader {
  AVFormatContext* in = nullptr;
  AVCodecContext* dec = nullptr;
  int video = -1;
  std::vector<int> audio;  // the sound tracks, in the order they're stored
  ~Reader() {
    if (in) avformat_close_input(&in);
    avcodec_free_context(&dec);
  }
  bool open(const fs::path& file, std::string* why) {
    auto fail = [&](std::string m) { *why = std::move(m); return false; };
    int r = avformat_open_input(&in, u8(file).c_str(), nullptr, nullptr);
    if (r < 0) return fail("open: " + av_err(r));
    avformat_find_stream_info(in, nullptr);
    video = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (video < 0) return fail("no video in the recording");
    for (unsigned i = 0; i < in->nb_streams; ++i) if (in->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) audio.push_back((int)i);
    AVStream* vs = in->streams[video];
    const AVCodec* dc = avcodec_find_decoder(vs->codecpar->codec_id);
    if (!dc) return fail(std::string("no decoder for ") + avcodec_get_name(vs->codecpar->codec_id));
    dec = avcodec_alloc_context3(dc);
    avcodec_parameters_to_context(dec, vs->codecpar);
    dec->thread_count = 0;  // all cores
    dec->pkt_timebase = vs->time_base;
    if ((r = avcodec_open2(dec, dc, nullptr)) < 0) return fail("decoder: " + av_err(r));
    return true;
  }
};

struct Out {
  AVFormatContext* fmt = nullptr;
  AVCodecContext* enc = nullptr;
  SwsContext* sws = nullptr;
  AVFrame* frame = nullptr;
  AVFrame* scaled = nullptr;
  AVPacket* pkt = nullptr;
  AVPacket* made = nullptr;
  void close_file() { if (fmt && fmt->pb) avio_closep(&fmt->pb); }
  ~Out() {
    close_file();
    if (fmt) avformat_free_context(fmt);
    avcodec_free_context(&enc);
    if (sws) sws_freeContext(sws);
    av_frame_free(&frame);
    av_frame_free(&scaled);
    av_packet_free(&pkt);
    av_packet_free(&made);
  }
};

AVCodecContext* open_encoder(int w, int h) {
  // The graphics card's encoder, or else Windows' own.
  for (const auto& [name, card] : {std::pair{"h264_nvenc", true}, {"h264_mf", true}, {"h264_mf", false}}) {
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
    // A super wide screen has more picture to pay for.
    e->bit_rate = kOutKbps * 1000LL * std::max<int64_t>(1280 * 720, (int64_t)w * h) / (1280 * 720);
    e->rc_max_rate = e->bit_rate * 3 / 2;
    e->rc_buffer_size = (int)(e->bit_rate * 2);
    e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (std::string(name) == "h264_nvenc") {
      av_opt_set(e->priv_data, "preset", "p5", 0);
      av_opt_set(e->priv_data, "rc", "vbr", 0);
    } else {
      av_opt_set(e->priv_data, "rate_control", "cbr", 0);
      av_opt_set_int(e->priv_data, "hw_encoding", card ? 1 : 0, 0);
    }
    if (avcodec_open2(e, c, nullptr) == 0) { log_info("multicam: encoding with {}{}", name, card ? "" : " (without the graphics card)"); return e; }
    avcodec_free_context(&e);
  }
  return nullptr;
}
}  // namespace

bool make_multicam_copy(const std::vector<CopyPart>& parts, const std::vector<SharedTrack>& tracks, const fs::path& dst, const std::atomic<bool>& cancel,
                        const std::function<void(double)>& progress, std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  if (parts.empty()) return fail("there's no video");
  std::string why;

  // The shape most of the recording has.
  int src_w = 0, src_h = 0;
  int64_t longest = -1, total_ms = 0;
  for (auto& p : parts) {
    Reader r;
    if (!r.open(p.file, &why)) return fail(why);
    const int64_t ms = r.in->duration > 0 ? r.in->duration / 1000 : 0;
    if (ms > longest) { longest = ms; src_w = r.dec->width; src_h = r.dec->height; }
    total_ms = std::max(total_ms, p.start_ms + ms);
  }
  int out_h = std::min(kOutH, src_h) & ~1, out_w = (int)((int64_t)src_w * out_h / std::max(1, src_h)) & ~1;
  if (out_w > 4096) { out_h = (int)((int64_t)out_h * 4096 / out_w) & ~1; out_w = 4096; }

  auto first = std::make_unique<Reader>();
  if (!first->open(parts[0].file, &why)) return fail(why);
  Out x;
  x.enc = open_encoder(out_w, out_h);
  if (!x.enc) return fail("no H.264 encoder available");
  const fs::path tmp = fs::path(dst.wstring() + L".part");
  avformat_alloc_output_context2(&x.fmt, nullptr, "mp4", u8(tmp).c_str());
  if (!x.fmt) return fail("mp4 context");
  AVStream* ov = avformat_new_stream(x.fmt, nullptr);
  avcodec_parameters_from_context(ov->codecpar, x.enc);
  ov->time_base = x.enc->time_base;
  struct Sound { int track = 0; AVStream* st = nullptr; AVRational tb{1, 48000}; int64_t last = INT64_MIN; };
  std::vector<Sound> sounds;
  for (auto& t : tracks) {
    if (t.track < 0 || t.track >= (int)first->audio.size()) continue;
    const AVStream* is = first->in->streams[first->audio[(size_t)t.track]];
    AVStream* as = avformat_new_stream(x.fmt, nullptr);
    avcodec_parameters_copy(as->codecpar, is->codecpar);
    as->codecpar->codec_tag = 0;
    as->time_base = is->time_base;
    as->disposition = sounds.empty() ? AV_DISPOSITION_DEFAULT : 0;  // players start with the full mix
    av_dict_set(&as->metadata, "title", t.name.c_str(), 0);
    av_dict_set(&as->metadata, "handler_name", t.name.c_str(), 0);
    sounds.push_back({t.track, as, is->time_base});
  }

  // Where each part's picture goes: its own shape, in the middle.
  std::vector<PictureSpan> spans;
  std::vector<CropRect> at;
  for (auto& p : parts) {
    int w = src_w, h = src_h;
    if (&p != &parts[0]) {
      Reader r;
      if (!r.open(p.file, &why)) return fail(why);
      w = r.dec->width, h = r.dec->height;
    } else {
      w = first->dec->width, h = first->dec->height;
    }
    int pw = out_w, ph = (int)((int64_t)out_w * h / std::max(1, w));
    if (ph > out_h) { ph = out_h; pw = (int)((int64_t)out_h * w / std::max(1, h)); }
    if (std::abs(pw - out_w) <= 4) pw = out_w;  // the same shape, but for rounding
    if (std::abs(ph - out_h) <= 4) ph = out_h;
    pw &= ~1, ph &= ~1;
    at.push_back({(out_w - pw) / 4 * 2, (out_h - ph) / 4 * 2, pw, ph});
    spans.push_back({spans.empty() ? 0 : p.start_ms, at.back()});
  }
  if (std::any_of(at.begin(), at.end(), [&](auto& r) { return r.w != out_w || r.h != out_h; })) av_dict_set(&x.fmt->metadata, "comment", spans_to_text(spans).c_str(), 0);

  int r = avio_open(&x.fmt->pb, u8(tmp).c_str(), AVIO_FLAG_WRITE);
  if (r < 0) return fail("write: " + av_err(r));
  AVDictionary* opts = nullptr;
  av_dict_set(&opts, "movflags", "+faststart", 0);
  r = avformat_write_header(x.fmt, &opts);
  av_dict_free(&opts);
  std::error_code ec;
  if (r < 0) {
    x.close_file();
    fs::remove(tmp, ec);
    return fail("mp4 header: " + av_err(r));
  }

  x.frame = av_frame_alloc();
  x.scaled = av_frame_alloc();
  x.scaled->format = AV_PIX_FMT_NV12;
  x.scaled->width = out_w;
  x.scaled->height = out_h;
  av_frame_get_buffer(x.scaled, 32);
  x.pkt = av_packet_alloc();
  x.made = av_packet_alloc();
  int64_t last_out = -1;
  bool ok = true;

  auto write_encoded = [&] {
    while (avcodec_receive_packet(x.enc, x.made) == 0) {
      av_packet_rescale_ts(x.made, x.enc->time_base, ov->time_base);
      x.made->stream_index = ov->index;
      if (av_interleaved_write_frame(x.fmt, x.made) < 0) ok = false;
    }
  };

  for (size_t pi = 0; pi < parts.size() && ok && !cancel; ++pi) {
    std::unique_ptr<Reader> in = std::move(first);
    if (!in) {
      in = std::make_unique<Reader>();
      if (!in->open(parts[pi].file, &why)) { ok = false; break; }
    }
    const AVStream* vs = in->in->streams[in->video];
    const CropRect& to = at[pi];
    const int64_t start = parts[pi].start_ms, start_out = av_rescale(start, kOutFps, 1000), first_ts = vs->start_time == AV_NOPTS_VALUE ? 0 : std::max<int64_t>(0, vs->start_time);
    if (to.w != out_w || to.h != out_h) {  // the bars
      av_frame_make_writable(x.scaled);
      for (int y = 0; y < out_h; ++y) std::fill_n(x.scaled->data[0] + y * x.scaled->linesize[0], out_w, (uint8_t)16);
      for (int y = 0; y < out_h / 2; ++y) std::fill_n(x.scaled->data[1] + y * x.scaled->linesize[1], out_w, (uint8_t)128);
    }
    auto take_frames = [&] {
      while (avcodec_receive_frame(in->dec, x.frame) == 0) {
        const int64_t ts = x.frame->best_effort_timestamp;
        // 60 fps -> 30 fps: keep the first frame that lands in each output slot.
        const int64_t out_pts = ts == AV_NOPTS_VALUE ? -1 : start_out + av_rescale_q(ts - first_ts, vs->time_base, x.enc->time_base);
        if (out_pts > last_out) {
          x.sws = sws_getCachedContext(x.sws, x.frame->width, x.frame->height, (AVPixelFormat)x.frame->format, to.w, to.h, AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr, nullptr, nullptr);
          av_frame_make_writable(x.scaled);
          uint8_t* data[4] = {x.scaled->data[0] + to.y * x.scaled->linesize[0] + to.x, x.scaled->data[1] + to.y / 2 * x.scaled->linesize[1] + to.x, nullptr, nullptr};
          sws_scale(x.sws, x.frame->data, x.frame->linesize, 0, x.frame->height, data, x.scaled->linesize);
          x.scaled->pts = out_pts;
          if (avcodec_send_frame(x.enc, x.scaled) == 0) write_encoded();
          last_out = out_pts;
          if (progress && total_ms > 0) progress(std::min(1.0, (double)out_pts * 1000 / kOutFps / (double)total_ms));
        }
        av_frame_unref(x.frame);
      }
    };
    while (ok && !cancel && av_read_frame(in->in, x.pkt) >= 0) {
      if (x.pkt->stream_index == in->video) {
        if (avcodec_send_packet(in->dec, x.pkt) == 0) take_frames();
      } else {
        for (auto& s : sounds) {
          if (s.track >= (int)in->audio.size() || in->audio[(size_t)s.track] != x.pkt->stream_index) continue;
          av_packet_rescale_ts(x.pkt, in->in->streams[x.pkt->stream_index]->time_base, s.st->time_base);
          const int64_t later = av_rescale_q(start, {1, 1000}, s.st->time_base);
          if (x.pkt->pts != AV_NOPTS_VALUE) x.pkt->pts += later;
          if (x.pkt->dts != AV_NOPTS_VALUE) x.pkt->dts += later;
          if (x.pkt->dts == AV_NOPTS_VALUE || x.pkt->dts <= s.last) break;  // the two parts overlap a tiny bit
          s.last = x.pkt->dts;
          x.pkt->stream_index = s.st->index;
          x.pkt->pos = -1;
          if (av_interleaved_write_frame(x.fmt, x.pkt) < 0) ok = false;
          break;
        }
      }
      av_packet_unref(x.pkt);
    }
    if (ok && !cancel) {
      avcodec_send_packet(in->dec, nullptr);
      take_frames();
    }
  }
  if (ok && !cancel) {
    avcodec_send_frame(x.enc, nullptr);
    write_encoded();
    ok = av_write_trailer(x.fmt) >= 0 && ok;
  }
  x.close_file();
  if (cancel || !ok) {
    fs::remove(tmp, ec);
    return fail(cancel ? "stopped: a game started" : why.empty() ? "encoding failed" : why);
  }
  fs::rename(tmp, dst, ec);
  if (ec) return fail("rename: " + ec.message());
  return true;
}

}  // namespace gl
