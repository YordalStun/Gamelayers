#include "pictures.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>
#include <format>

using Microsoft::WRL::ComPtr;

namespace gl {
Frame new_picture(int w, int h, AVPixelFormat fmt) {
  Frame f(av_frame_alloc());
  f->format = fmt;
  f->width = w;
  f->height = h;
  if (av_frame_get_buffer(f.get(), 0) < 0) return nullptr;
  return f;
}

namespace {
std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}

class FilePictures : public Pictures {
 public:
  ~FilePictures() override {
    av_packet_free(&pkt_);
    avcodec_free_context(&dec_);
    avformat_close_input(&in_);
  }
  bool open(const fs::path& file, std::string* why, bool* other_way, bool whole_only) {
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
    dec_->thread_count = whole_only ? 2 : 0;
    if (whole_only) dec_->skip_frame = AVDISCARD_NONKEY;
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

}  // namespace

std::unique_ptr<Pictures> open_pictures(const fs::path& file, std::string* why, bool whole_only) {
  bool other_way = false;
  auto a = std::make_unique<FilePictures>();
  if (a->open(file, why, &other_way, whole_only)) return a;
  if (!other_way) return nullptr;
  const std::string first = *why;
  auto b = std::make_unique<WindowsPictures>();
  if (b->open(file, why)) return b;
  *why = first + ", and " + *why;
  return nullptr;
}

}  // namespace gl
