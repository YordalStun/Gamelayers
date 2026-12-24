#include "clip_render.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include "clip_sound.h"
#include "ffmpeg.h"
#include "gl/limiter.h"
#include "gl/log.h"
extern "C" {
#include <libavutil/pixdesc.h>
}

using Microsoft::WRL::ComPtr;

namespace gl {
namespace {
std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}
struct FrameDel { void operator()(AVFrame* f) const { av_frame_free(&f); } };
using Frame = std::unique_ptr<AVFrame, FrameDel>;

Frame new_picture(int w, int h, AVPixelFormat fmt = AV_PIX_FMT_YUV420P) {
  Frame f(av_frame_alloc());
  f->format = fmt;
  f->width = w;
  f->height = h;
  if (av_frame_get_buffer(f.get(), 0) < 0) return nullptr;
  return f;
}

// ---------------------------------------------------------------- pictures out of a recording

class Pictures {
 public:
  virtual ~Pictures() = default;
  virtual bool seek(int64_t ms) = 0;                 // to a whole picture at or before this
  virtual Frame next(int64_t* ms) = 0;               // null at the end
};

class FilePictures : public Pictures {
 public:
  ~FilePictures() override {
    av_packet_free(&pkt_);
    avcodec_free_context(&dec_);
    avformat_close_input(&in_);
  }
  bool open(const fs::path& file, std::string* why, bool* other_way) {
    int r = avformat_open_input(&in_, u8(file).c_str(), nullptr, nullptr);
    if (r < 0) { *why = "open: " + av_err(r); return false; }
    if ((r = avformat_find_stream_info(in_, nullptr)) < 0) { *why = "info: " + av_err(r); return false; }
    vs_ = av_find_best_stream(in_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (vs_ < 0) { *why = "no picture in this video"; return false; }
    for (unsigned i = 0; i < in_->nb_streams; ++i) if ((int)i != vs_) in_->streams[i]->discard = AVDISCARD_ALL;
    auto* s = in_->streams[vs_];
    const AVCodec* c = avcodec_find_decoder(s->codecpar->codec_id);
    dec_ = c ? avcodec_alloc_context3(c) : nullptr;
    if (!dec_ || avcodec_parameters_to_context(dec_, s->codecpar) < 0) {
      *why = std::string("no decoder for ") + avcodec_get_name(s->codecpar->codec_id);
      *other_way = true;  // Windows may have one
      return false;
    }
    dec_->pkt_timebase = s->time_base;
    dec_->thread_count = 0;
    if ((r = avcodec_open2(dec_, c, nullptr)) < 0) { *why = "decoder: " + av_err(r); return false; }
    pkt_ = av_packet_alloc();
    return true;
  }
  bool seek(int64_t ms) override {
    auto* s = in_->streams[vs_];
    if (av_seek_frame(in_, vs_, av_rescale_q(ms, {1, 1000}, s->time_base), AVSEEK_FLAG_BACKWARD) < 0 && av_seek_frame(in_, vs_, 0, AVSEEK_FLAG_BACKWARD) < 0) return false;
    avcodec_flush_buffers(dec_);
    end_ = false;
    return true;
  }
  Frame next(int64_t* ms) override {
    Frame f(av_frame_alloc());
    for (;;) {
      int r = avcodec_receive_frame(dec_, f.get());
      if (r >= 0) {
        *ms = av_rescale_q(f->best_effort_timestamp, in_->streams[vs_]->time_base, {1, 1000});
        return f;
      }
      if (r != AVERROR(EAGAIN) || end_) return nullptr;
      if (av_read_frame(in_, pkt_) < 0) {
        end_ = true;
        avcodec_send_packet(dec_, nullptr);
        continue;
      }
      if (pkt_->stream_index == vs_) avcodec_send_packet(dec_, pkt_);
      av_packet_unref(pkt_);
    }
  }

 private:
  AVFormatContext* in_ = nullptr;
  AVCodecContext* dec_ = nullptr;
  AVPacket* pkt_ = nullptr;
  int vs_ = -1;
  bool end_ = false;
};

// Through Windows, for what this build can't decode itself: matches that were shrunk to AV1.
class WindowsPictures : public Pictures {
 public:
  ~WindowsPictures() override {
    rd_.Reset();
    if (up_) MFShutdown();
  }
  bool open(const fs::path& file, std::string* why) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    up_ = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    ComPtr<IMFAttributes> at;
    ComPtr<IMFMediaType> want, have;
    MFCreateAttributes(&at, 1);
    if (at) at->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    HRESULT hr = MFCreateSourceReaderFromURL(file.c_str(), at.Get(), &rd_);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&want);
    if (SUCCEEDED(hr)) {
      want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
      want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
      hr = rd_->SetCurrentMediaType(kVideo, nullptr, want.Get());
    }
    if (SUCCEEDED(hr)) hr = rd_->GetCurrentMediaType(kVideo, &have);
    if (SUCCEEDED(hr)) {
      UINT32 w = 0, h = 0, stride = 0;
      hr = MFGetAttributeSize(have.Get(), MF_MT_FRAME_SIZE, &w, &h);
      w_ = (int)w;
      h_ = (int)h;
      stride_ = SUCCEEDED(have->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) && (int)stride > 0 ? (int)stride : w_;
      MFVideoArea a{};
      if (SUCCEEDED(have->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&a), sizeof a, nullptr)) && a.Area.cx > 0) {
        show_w_ = (int)a.Area.cx;
        show_h_ = (int)a.Area.cy;
      }
    }
    if (FAILED(hr)) *why = std::format("Windows can't play it either (0x{:08X})", (unsigned)hr);
    return SUCCEEDED(hr) && w_ > 0 && h_ > 0;
  }
  bool seek(int64_t ms) override {
    PROPVARIANT v;
    PropVariantInit(&v);
    v.vt = VT_I8;
    v.hVal.QuadPart = ms * 10'000;
    return SUCCEEDED(rd_->SetCurrentPosition(GUID_NULL, v));
  }
  Frame next(int64_t* ms) override {
    for (int i = 0; i < 400; ++i) {
      DWORD flags = 0;
      LONGLONG t = 0;
      ComPtr<IMFSample> s;
      if (FAILED(rd_->ReadSample(kVideo, 0, nullptr, &flags, &t, &s)) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) return nullptr;
      if (!s) continue;
      ComPtr<IMFMediaBuffer> b;
      BYTE* p = nullptr;
      DWORD len = 0;
      if (FAILED(s->ConvertToContiguousBuffer(&b)) || FAILED(b->Lock(&p, nullptr, &len))) return nullptr;
      Frame f;
      if (len >= (DWORD)(stride_ * h_ * 3 / 2)) f = new_picture(show_w_ ? std::min(show_w_, w_) : w_, show_h_ ? std::min(show_h_, h_) : h_, AV_PIX_FMT_NV12);
      if (f) {
        for (int y = 0; y < f->height; ++y) memcpy(f->data[0] + y * f->linesize[0], p + y * stride_, (size_t)f->width);
        for (int y = 0; y < (f->height + 1) / 2; ++y) memcpy(f->data[1] + y * f->linesize[1], p + (h_ + y) * stride_, (size_t)f->width);
        f->colorspace = AVCOL_SPC_BT709;
        f->color_primaries = AVCOL_PRI_BT709;
        f->color_trc = AVCOL_TRC_BT709;
        f->color_range = AVCOL_RANGE_MPEG;
      }
      b->Unlock();
      *ms = t / 10'000;
      return f;
    }
    return nullptr;
  }

 private:
  static constexpr DWORD kVideo = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
  ComPtr<IMFSourceReader> rd_;
  int w_ = 0, h_ = 0, stride_ = 0, show_w_ = 0, show_h_ = 0;
  bool up_ = false;
};

std::unique_ptr<Pictures> open_pictures(const fs::path& file, std::string* why) {
  bool other_way = false;
  auto a = std::make_unique<FilePictures>();
  if (a->open(file, why, &other_way)) return a;
  if (!other_way) return nullptr;
  const std::string first = *why;
  auto b = std::make_unique<WindowsPictures>();
  if (b->open(file, why)) return b;
  *why = first + ", and " + *why;
  return nullptr;
}

// ---------------------------------------------------------------- fitting them into the clip's frame

class Fitter {
 public:
  Fitter(int w, int h) : w_(w), h_(h) {}
  ~Fitter() {
    for (auto& [k, s] : sws_) sws_freeContext(s);
  }
  // `inside`: the picture itself, without the bars around it.
  Frame fit(const AVFrame* src, CropRect inside, float pan, bool whole) {
    Frame out = new_picture(w_, h_);
    if (!out) return nullptr;
    inside.w &= ~1;
    inside.h &= ~1;
    if (inside.w < 16 || inside.h < 16) inside = {0, 0, src->width & ~1, src->height & ~1};
    const double aspect = (double)w_ / h_;
    CropRect fill = crop_to_fill(inside.w, inside.h, aspect, pan);
    fill.x += inside.x;
    fill.y += inside.y;
    const bool same_shape = fill.w == inside.w && fill.h == inside.h;
    if (!whole || same_shape) {
      if (!scale(src, fill, out.get(), {0, 0, w_, h_}, SWS_BICUBIC, 0)) return nullptr;
    } else {
      // All of it, in front of itself: blurred and darker.
      Frame tiny = new_picture(64, 36);
      if (!tiny || !scale(src, fill, tiny.get(), {0, 0, 64, 36}, SWS_AREA, 1)) return nullptr;
      soften(tiny.get());
      if (!scale(tiny.get(), {0, 0, 64, 36}, out.get(), {0, 0, w_, h_}, SWS_BICUBIC, 2)) return nullptr;
      const double k = std::min((double)w_ / inside.w, (double)h_ / inside.h);
      const int dw = std::min(w_, (int)std::lround(inside.w * k / 2) * 2), dh = std::min(h_, (int)std::lround(inside.h * k / 2) * 2);
      if (!scale(src, inside, out.get(), {(w_ - dw) / 4 * 2, (h_ - dh) / 4 * 2, dw, dh}, SWS_BICUBIC, 3)) return nullptr;
    }
    return out;
  }

 private:
  // Pointers to a piece of a picture, for swscale. x and y are even.
  static bool piece(const AVFrame* f, const CropRect& r, uint8_t* data[4], int step[4]) {
    const auto* d = av_pix_fmt_desc_get((AVPixelFormat)f->format);
    if (!d) return false;
    const int planes = av_pix_fmt_count_planes((AVPixelFormat)f->format);
    for (int i = 0; i < 4; ++i) { data[i] = nullptr; step[i] = 0; }
    for (int i = 0; i < planes; ++i) {
      const bool chroma = i > 0 && !(d->flags & AV_PIX_FMT_FLAG_RGB) && i < 3;
      int bytes = 1;
      for (int c = 0; c < d->nb_components; ++c) if (d->comp[c].plane == i) { bytes = d->comp[c].step; break; }
      const int x = chroma ? r.x >> d->log2_chroma_w : r.x, y = chroma ? r.y >> d->log2_chroma_h : r.y;
      data[i] = f->data[i] + y * f->linesize[i] + x * bytes;
      step[i] = f->linesize[i];
    }
    return true;
  }
  bool scale(const AVFrame* src, const CropRect& from, AVFrame* dst, const CropRect& to, int how, int slot) {
    auto& s = sws_[slot];
    s = sws_getCachedContext(s, from.w, from.h, (AVPixelFormat)src->format, to.w, to.h, AV_PIX_FMT_YUV420P, how, nullptr, nullptr, nullptr);
    if (!s) return false;
    uint8_t *a[4], *b[4];
    int as[4], bs[4];
    if (!piece(src, from, a, as) || !piece(dst, to, b, bs)) return false;
    return sws_scale(s, a, as, 0, from.h, b, bs) > 0;
  }
  static void soften(AVFrame* f) {
    for (int p = 0; p < 3; ++p) {
      const int w = p ? f->width / 2 : f->width, h = p ? f->height / 2 : f->height;
      std::vector<float> a((size_t)(w * h)), b(a.size());
      for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) a[(size_t)(y * w + x)] = f->data[p][y * f->linesize[p] + x];
      const int r = p ? 2 : 4;
      for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
          float s = 0;
          for (int k = -r; k <= r; ++k) s += a[(size_t)(y * w + std::clamp(x + k, 0, w - 1))];
          b[(size_t)(y * w + x)] = s / (float)(2 * r + 1);
        }
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
          float s = 0;
          for (int k = -r; k <= r; ++k) s += b[(size_t)(std::clamp(y + k, 0, h - 1) * w + x)];
          a[(size_t)(y * w + x)] = s / (float)(2 * r + 1);
        }
      }
      for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const float v = a[(size_t)(y * w + x)];
        f->data[p][y * f->linesize[p] + x] = (uint8_t)std::clamp(p ? 128 + (v - 128) * 0.8f : 16 + (v - 16) * 0.5f, 0.f, 255.f);
      }
    }
  }
  int w_, h_;
  std::map<int, SwsContext*> sws_;
};

// ---------------------------------------------------------------- writing

struct Writer {
  AVFormatContext* out = nullptr;
  AVCodecContext* video = nullptr;
  AVStream* vs = nullptr;
  struct Sound { AVCodecContext* enc = nullptr; AVStream* s = nullptr; std::vector<float> l, r; int64_t at = 0; Limiter limit; };
  std::vector<Sound> sounds;
  AVPacket* pkt = av_packet_alloc();
  std::string encoder, why;
  ~Writer() {
    av_packet_free(&pkt);
    avcodec_free_context(&video);
    for (auto& s : sounds) avcodec_free_context(&s.enc);
    if (out) {
      if (out->pb) avio_closep(&out->pb);
      avformat_free_context(out);
    }
  }
  bool fail(std::string m) { if (why.empty()) why = std::move(m); return false; }

  bool open_video(const ClipOutput& o, ClipFormat format, bool tight, const AVFrame* first) {
    std::vector<const char*> names = format == ClipFormat::Mp4Av1 ? std::vector<const char*>{"av1_nvenc", "libsvtav1"} : std::vector<const char*>{"h264_nvenc", "h264_mf"};
    std::string last = "no encoder for this in here";
    for (const char* n : names) {
      const AVCodec* c = avcodec_find_encoder_by_name(n);
      if (!c) continue;
      const std::string name = n;
      const bool nv = name.ends_with("nvenc"), svt = name == "libsvtav1";
      AVCodecContext* e = avcodec_alloc_context3(c);
      e->width = o.width;
      e->height = o.height;
      e->pix_fmt = name == "h264_mf" ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
      e->time_base = {1, o.fps};
      e->framerate = {o.fps, 1};
      e->gop_size = o.fps * 2;
      e->max_b_frames = nv && name != "av1_nvenc" ? 2 : 0;
      e->bit_rate = o.video_kbps * 1000LL;
      e->rc_max_rate = e->bit_rate * (tight ? 13 : 20) / 10;
      e->rc_buffer_size = (int)std::min<int64_t>(e->bit_rate * 2, INT_MAX);
      e->color_range = first->color_range == AVCOL_RANGE_UNSPECIFIED ? AVCOL_RANGE_MPEG : first->color_range;
      e->colorspace = first->colorspace;
      e->color_primaries = first->color_primaries;
      e->color_trc = first->color_trc;
      if (out->oformat->flags & AVFMT_GLOBALHEADER) e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
      AVDictionary* d = nullptr;
      if (nv) {
        av_dict_set(&d, "preset", "p6", 0);
        av_dict_set(&d, "tune", "hq", 0);
        av_dict_set(&d, "rc", "vbr", 0);
        av_dict_set(&d, "multipass", "fullres", 0);
        av_dict_set(&d, "spatial-aq", "1", 0);
        if (name == "h264_nvenc") av_dict_set(&d, "profile", "high", 0);
      } else if (svt) {
        av_dict_set(&d, "preset", "8", 0);
        e->rc_max_rate = 0;  // it only takes a ceiling together with a fixed quality
        e->rc_buffer_size = 0;
      } else {
        av_dict_set(&d, "rate_control", tight ? "cbr" : "pc_vbr", 0);
        av_dict_set(&d, "hw_encoding", "1", 0);
      }
      int r = avcodec_open2(e, c, &d);
      av_dict_free(&d);
      if (r < 0 && name == "h264_mf") {  // the graphics card's encoder isn't there: Windows' own
        avcodec_free_context(&e);
        e = avcodec_alloc_context3(c);
        e->width = o.width; e->height = o.height; e->pix_fmt = AV_PIX_FMT_NV12;
        e->time_base = {1, o.fps}; e->framerate = {o.fps, 1}; e->gop_size = o.fps * 2; e->bit_rate = o.video_kbps * 1000LL;
        if (out->oformat->flags & AVFMT_GLOBALHEADER) e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        r = avcodec_open2(e, c, nullptr);
      }
      if (r >= 0) { video = e; encoder = name; return true; }
      last = name + ": " + av_err(r);
      avcodec_free_context(&e);
    }
    return fail("the video can't be made: " + last);
  }

  bool open(const fs::path& file, const RenderJob& job, const std::vector<std::string>& titles, int video_kbps, const AVFrame* first) {
    avformat_alloc_output_context2(&out, nullptr, job.format == ClipFormat::Mkv ? "matroska" : "mp4", u8(file).c_str());
    if (!out) return fail("no such file kind");
    ClipOutput o = job.out;
    o.video_kbps = video_kbps;
    if (!open_video(o, job.format, job.limit_bytes > 0, first)) return false;
    vs = avformat_new_stream(out, nullptr);
    avcodec_parameters_from_context(vs->codecpar, video);
    vs->time_base = video->time_base;
    vs->avg_frame_rate = video->framerate;
    const AVCodec* ac = avcodec_find_encoder(AV_CODEC_ID_AAC);
    for (size_t i = 0; i < titles.size(); ++i) {
      Sound s;
      s.enc = ac ? avcodec_alloc_context3(ac) : nullptr;
      if (!s.enc) return fail("no sound encoder");
      s.enc->sample_rate = 48000;
      s.enc->sample_fmt = AV_SAMPLE_FMT_FLTP;
      av_channel_layout_default(&s.enc->ch_layout, 2);
      s.enc->bit_rate = std::min(job.out.audio_kbps, 192) * 1000LL;
      s.enc->time_base = {1, 48000};
      if (out->oformat->flags & AVFMT_GLOBALHEADER) s.enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
      const int r = avcodec_open2(s.enc, ac, nullptr);
      s.s = r < 0 ? nullptr : avformat_new_stream(out, nullptr);
      if (s.s) {
        avcodec_parameters_from_context(s.s->codecpar, s.enc);
        s.s->time_base = {1, 48000};
        av_dict_set(&s.s->metadata, "title", titles[i].c_str(), 0);
        av_dict_set(&s.s->metadata, "handler_name", titles[i].c_str(), 0);
        s.s->disposition = i == 0 ? AV_DISPOSITION_DEFAULT : 0;
      }
      sounds.push_back(std::move(s));
      if (r < 0) return fail("sound: " + av_err(r));
    }
    int r = avio_open(&out->pb, u8(file).c_str(), AVIO_FLAG_WRITE);
    if (r < 0) return fail("the folder can't be written to: " + av_err(r));
    AVDictionary* d = nullptr;
    if (job.format != ClipFormat::Mkv) av_dict_set(&d, "movflags", "+faststart", 0);
    r = avformat_write_header(out, &d);
    av_dict_free(&d);
    return r >= 0 || fail("header: " + av_err(r));
  }

  bool drain(AVCodecContext* e, AVStream* s) {
    while (avcodec_receive_packet(e, pkt) == 0) {
      if (e == video && pkt->duration == 0) pkt->duration = 1;
      av_packet_rescale_ts(pkt, e->time_base, s->time_base);
      pkt->stream_index = s->index;
      if (const int r = av_interleaved_write_frame(out, pkt); r < 0) return fail(r == AVERROR(ENOSPC) ? "the drive is full" : "write: " + av_err(r));
    }
    return true;
  }
  bool picture(Frame f, int64_t n) {
    if (video->pix_fmt == AV_PIX_FMT_NV12) {
      Frame g = new_picture(f->width, f->height, AV_PIX_FMT_NV12);
      if (!g) return fail("out of memory");
      for (int y = 0; y < f->height; ++y) memcpy(g->data[0] + y * g->linesize[0], f->data[0] + y * f->linesize[0], (size_t)f->width);
      for (int y = 0; y < f->height / 2; ++y) {
        const uint8_t *u = f->data[1] + y * f->linesize[1], *v = f->data[2] + y * f->linesize[2];
        uint8_t* o = g->data[1] + y * g->linesize[1];
        for (int x = 0; x < f->width / 2; ++x) { o[x * 2] = u[x]; o[x * 2 + 1] = v[x]; }
      }
      f = std::move(g);
    }
    f->pts = n;
    f->duration = 1;
    f->color_range = video->color_range;
    f->colorspace = video->colorspace;
    f->color_primaries = video->color_primaries;
    f->color_trc = video->color_trc;
    if (const int r = avcodec_send_frame(video, f.get()); r < 0) return fail(encoder + ": " + av_err(r));
    return drain(video, vs);
  }
  // Adds sound (left, right, ...) and encodes what makes whole AAC frames, or everything at the end.
  bool sound(size_t i, const float* p, size_t frames, bool last) {
    Sound& s = sounds[i];
    for (size_t k = 0; k < frames; ++k) {
      float l = p[k * 2], r = p[k * 2 + 1];
      s.limit.run(l, r);
      s.l.push_back(l);
      s.r.push_back(r);
    }
    const size_t want = s.enc->frame_size > 0 ? (size_t)s.enc->frame_size : 1024;
    size_t done = 0;
    while (s.l.size() - done >= want || (last && s.l.size() > done)) {
      const size_t n = std::min(want, s.l.size() - done);
      Frame f(av_frame_alloc());
      f->nb_samples = (int)n;
      f->format = AV_SAMPLE_FMT_FLTP;
      f->sample_rate = 48000;
      av_channel_layout_copy(&f->ch_layout, &s.enc->ch_layout);
      if (av_frame_get_buffer(f.get(), 0) < 0) return fail("out of memory");
      memcpy(f->data[0], s.l.data() + done, n * sizeof(float));
      memcpy(f->data[1], s.r.data() + done, n * sizeof(float));
      f->pts = s.at;
      s.at += (int64_t)n;
      done += n;
      if (const int r = avcodec_send_frame(s.enc, f.get()); r < 0) return fail("sound: " + av_err(r));
      if (!drain(s.enc, s.s)) return false;
    }
    s.l.erase(s.l.begin(), s.l.begin() + (std::ptrdiff_t)done);
    s.r.erase(s.r.begin(), s.r.begin() + (std::ptrdiff_t)done);
    if (last) {
      avcodec_send_frame(s.enc, nullptr);
      return drain(s.enc, s.s);
    }
    return true;
  }
  bool finish() {
    avcodec_send_frame(video, nullptr);
    if (!drain(video, vs)) return false;
    if (const int r = av_write_trailer(out); r < 0) return fail(r == AVERROR(ENOSPC) ? "the drive is full" : "end: " + av_err(r));
    const int r = avio_closep(&out->pb);
    return r >= 0 || fail("end: " + av_err(r));
  }
};

const char* sound_name(ClipSound s) {
  switch (s) {
    case ClipSound::Game: return "Game";
    case ClipSound::Discord: return "Discord";
    case ClipSound::Mic: return "Mic";
    case ClipSound::Rest: return "Rest of system";
    default: return "Everything";
  }
}

bool render_once(const RenderJob& job, const fs::path& tmp, int video_kbps, const std::function<bool()>& cancel,
                 const std::function<void(double)>& progress, std::string* why, RenderResult* res) {
  auto fail = [&](std::string m) { *why = std::move(m); return false; };
  int64_t total_ms = 0;
  for (auto& p : job.pieces) total_ms += p.to_ms - p.from_ms;
  if (total_ms <= 0) return fail("the clip has no length");
  const int fps = std::max(1, job.out.fps);

  // The mix first, so every player plays that; an .mkv has each sound on its own after it.
  std::vector<std::string> titles{"Mix"};
  std::vector<ClipSound> kinds;
  if (job.format == ClipFormat::Mkv) {
    for (int k = 0; k < kClipSounds; ++k)
      if (std::any_of(job.pieces.begin(), job.pieces.end(), [&](auto& p) { return std::any_of(p.sounds.begin(), p.sounds.end(), [&](auto& s) { return s.kind == (ClipSound)k; }); }))
        kinds.push_back((ClipSound)k);
    if (kinds.size() > 1) for (auto k : kinds) titles.push_back(sound_name(k));
    else kinds.clear();
  }

  Writer wr;
  Fitter fit(job.out.width, job.out.height);
  int64_t before_ms = 0, n = 0, sound_at = 0;
  bool opened = false;
  int64_t told = 0;
  for (size_t pi = 0; pi < job.pieces.size(); ++pi) {
    const RenderPiece& p = job.pieces[pi];
    std::string e;
    auto pics = open_pictures(p.file, &e);
    if (!pics) return fail(e);
    if (!pics->seek(p.from_ms)) return fail("that moment can't be found in the video");
    TrackReader rd;
    const bool heard = !p.sounds.empty() && rd.open(p.file);
    if (heard) {
      std::vector<int> want;
      for (auto& s : p.sounds) want.push_back(s.track);
      rd.only(want);
      rd.seek(p.from_ms);
    }
    Frame now, next;
    int64_t now_ms = 0, next_ms = 0;
    next = pics->next(&next_ms);
    if (!next) return fail("there's no picture at that moment");
    const int64_t end_ms = before_ms + (p.to_ms - p.from_ms);
    const int64_t last_frame = av_rescale(end_ms, fps, 1000), last_sound = av_rescale(end_ms, 48000, 1000), first_sound = sound_at;
    std::vector<std::vector<float>> tracks;
    std::vector<float> mix, one;
    for (; n < last_frame; ++n) {
      if (cancel && cancel()) return fail("cancelled");
      const int64_t at = p.from_ms + av_rescale(n, 1000, fps) - before_ms;
      while (next && (!now || next_ms <= at)) {
        now = std::move(next);
        now_ms = next_ms;
        next = pics->next(&next_ms);
      }
      CropRect inside;
      for (auto& s : p.picture) if (s.at_ms <= now_ms || &s == &p.picture.front()) inside = s.r;
      if (!opened) {
        if (!wr.open(tmp, job, titles, video_kbps, now.get())) return fail(wr.why);
        opened = true;
      }
      Frame f = fit.fit(now.get(), inside, p.pan, p.whole);
      if (!f) return fail("this picture can't be drawn");
      if (!wr.picture(std::move(f), n)) return fail(wr.why);

      // Its sound, up to the next picture.
      const int64_t to = n + 1 == last_frame ? last_sound : std::min(last_sound, av_rescale(n + 1, 48000, fps));
      if (const int64_t m = to - sound_at; m > 0) {
        if (heard) rd.read((size_t)m, tracks);
        auto add = [&](std::vector<float>& into, const RenderPiece::Sound& s) {
          if (!heard || s.track < 0 || s.track >= (int)tracks.size() || s.gain <= 0) return;
          const auto& t = tracks[(size_t)s.track];
          for (int64_t i = 0; i < m; ++i) {
            // 4 ms in and out at a cut, so there's no click.
            const float edge = (float)std::clamp((double)std::min(sound_at + i - first_sound, last_sound - 1 - sound_at - i) / 192, 0.0, 1.0) * s.gain;
            float l = t[(size_t)i * 2], r = t[(size_t)i * 2 + 1];
            if (s.mono) l = r = std::abs(l) < 1e-6f ? r : std::abs(r) < 1e-6f ? l : (l + r) / 2;
            into[(size_t)i * 2] += l * edge;
            into[(size_t)i * 2 + 1] += r * edge;
          }
        };
        mix.assign((size_t)m * 2, 0.f);
        for (auto& s : p.sounds) add(mix, s);
        if (!wr.sound(0, mix.data(), (size_t)m, false)) return fail(wr.why);
        for (size_t k = 0; k < kinds.size(); ++k) {
          one.assign((size_t)m * 2, 0.f);
          for (auto& s : p.sounds)
            if (s.kind == kinds[k]) {
              auto full = s;
              full.gain = 1;  // for editing: as it was recorded
              add(one, full);
            }
          if (!wr.sound(k + 1, one.data(), (size_t)m, false)) return fail(wr.why);
        }
        sound_at = to;
      }
      if (progress && steady_ms() - told > 100) {
        told = steady_ms();
        progress((double)n / (double)std::max<int64_t>(1, av_rescale(total_ms, fps, 1000)));
      }
    }
    before_ms = end_ms;
  }
  if (!opened) return fail("the clip is too short");
  for (size_t i = 0; i < titles.size(); ++i) if (!wr.sound(i, nullptr, 0, true)) return fail(wr.why);
  if (!wr.finish()) return fail(wr.why);
  res->encoder = wr.encoder;
  res->frames = (int)n;
  return true;
}
}  // namespace

bool render_clip(const RenderJob& job, const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                 std::string* err, RenderResult* result) {
  RenderResult res;
  std::string why;
  std::error_code ec;
  const fs::path tmp = job.dst.parent_path() / (L"~" + job.dst.stem().wstring() + L".part");
  int kbps = job.out.video_kbps;
  bool ok = false;
  for (int go = 1; go <= 4; ++go) {
    res.tries = go;
    ok = render_once(job, tmp, kbps, cancel, progress, &why, &res);
    if (!ok) break;
    res.bytes = (int64_t)fs::file_size(tmp, ec);
    if (!job.limit_bytes || res.bytes <= job.limit_bytes) break;
    // The encoder took more than it was given. Give it less, by as much as it went over.
    const double over = (double)res.bytes / (double)job.limit_bytes;
    log_info("clip: {} at {} kbit/s is over the limit, once more", format_bytes((uint64_t)res.bytes), kbps);
    kbps = std::max(40, (int)(kbps / over * 0.94) - (int)(job.out.audio_kbps * (over - 1)));
    ok = false;
    why = "it doesn't fit, even when it's blurry. Make it shorter.";
  }
  if (ok) {
    fs::rename(tmp, job.dst, ec);
    if (ec) {
      ok = false;
      why = "it can't be put in that folder: " + ec.message();
    }
  }
  if (!ok) fs::remove(tmp, ec);
  if (ok) log_info("clip: {} frames with {} in {} go(es), {}", res.frames, res.encoder, res.tries, format_bytes((uint64_t)res.bytes));
  if (!ok && err) *err = why;
  if (result) *result = res;
  return ok;
}

}  // namespace gl
