#include "thumbs.h"
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <format>
#include <memory>
#include "ffmpeg.h"
#include "gl/log.h"
#include "gl/util.h"

namespace gl {
using Microsoft::WRL::ComPtr;

namespace {

bool save_jpeg(const fs::path& file, const uint8_t* bgr, int w, int h, int stride);
}  // namespace

bool save_jpeg_bgr(const fs::path& file, const uint8_t* bgr, int w, int h, int stride) {
  return save_jpeg(file, bgr, w, h, stride);
}

namespace {
bool save_jpeg(const fs::path& file, const uint8_t* bgr, int w, int h, int stride) {
  ComPtr<IWICImagingFactory> f;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
  fs::path tmp = file;
  tmp += L".part";
  ComPtr<IWICStream> st;
  ComPtr<IWICBitmapEncoder> enc;
  ComPtr<IWICBitmapFrameEncode> fr;
  ComPtr<IPropertyBag2> props;
  bool ok = SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(tmp.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc)) &&
            SUCCEEDED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache)) &&
            SUCCEEDED(enc->CreateNewFrame(&fr, &props));
  if (ok) {
    PROPBAG2 opt{};
    opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_R4;
    v.fltVal = 0.85f;
    props->Write(1, &opt, &v);
    WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
    ok = SUCCEEDED(fr->Initialize(props.Get())) && SUCCEEDED(fr->SetSize(w, h)) &&
         SUCCEEDED(fr->SetPixelFormat(&pf)) && IsEqualGUID(pf, GUID_WICPixelFormat24bppBGR) &&
         SUCCEEDED(fr->WritePixels(h, stride, stride * h, const_cast<BYTE*>(bgr))) && SUCCEEDED(fr->Commit()) &&
         SUCCEEDED(enc->Commit());
  }
  fr.Reset();
  enc.Reset();
  st.Reset();
  std::error_code ec;
  if (!ok) { fs::remove(tmp, ec); return false; }
  fs::rename(tmp, file, ec);
  return !ec;
}

struct Decoder {
  AVFormatContext* fmt = nullptr;
  AVCodecContext* dec = nullptr;
  int vs = -1;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* frm = av_frame_alloc();
  ~Decoder() {
    av_frame_free(&frm);
    av_packet_free(&pkt);
    avcodec_free_context(&dec);
    avformat_close_input(&fmt);
  }
  bool open(const fs::path& p) {
    std::string u = narrow(p.wstring());
    if (avformat_open_input(&fmt, u.c_str(), nullptr, nullptr) < 0) return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
    const AVCodec* c = nullptr;
    vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &c, 0);
    if (vs < 0 || !c) return false;
    dec = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(dec, fmt->streams[vs]->codecpar);
    dec->thread_count = 2;
    return avcodec_open2(dec, c, nullptr) >= 0;
  }
  // First frame at or after t_ms (file time). Returns nullptr at the end.
  AVFrame* frame_at(int64_t t_ms) {
    AVStream* s = fmt->streams[vs];
    const int64_t target = av_rescale_q(t_ms, AVRational{1, 1000}, s->time_base);
    if (av_seek_frame(fmt, vs, target, AVSEEK_FLAG_BACKWARD) < 0) return nullptr;
    avcodec_flush_buffers(dec);
    int guard = 0;
    while (av_read_frame(fmt, pkt) >= 0) {
      if (pkt->stream_index != vs) { av_packet_unref(pkt); continue; }
      int r = avcodec_send_packet(dec, pkt);
      av_packet_unref(pkt);
      if (r < 0 && r != AVERROR(EAGAIN)) return nullptr;
      while (avcodec_receive_frame(dec, frm) >= 0) {
        if (frm->best_effort_timestamp >= target || ++guard > 600) return frm;
      }
    }
    return nullptr;
  }
};

bool save_frame(const AVFrame* f, const fs::path& file, int w, int h) {
  SwsContext* sws = sws_getContext(f->width, f->height, (AVPixelFormat)f->format, w, h, AV_PIX_FMT_BGR24,
                                   SWS_BICUBIC, nullptr, nullptr, nullptr);
  if (!sws) return false;
  const int stride = (w * 3 + 3) & ~3;
  std::vector<uint8_t> buf((size_t)stride * h);
  uint8_t* dst[4] = {buf.data(), nullptr, nullptr, nullptr};
  int ls[4] = {stride, 0, 0, 0};
  sws_scale(sws, f->data, f->linesize, 0, f->height, dst, ls);
  sws_freeContext(sws);
  return save_jpeg(file, buf.data(), w, h, stride);
}

}  // namespace

bool make_thumbnails(const fs::path& dir, Session& s) {
  try {
    if (s.files.empty()) return false;
    HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    struct CoGuard { HRESULT hr; ~CoGuard() { if (SUCCEEDED(hr)) CoUninitialize(); } } cg{co};

    auto shots = pick_thumb_times(s.markers, s.duration_ms(), 8);
    if (shots.empty()) return false;
    std::error_code ec;
    fs::create_directories(dir / L"frames", ec);
    // The tile picture: your first big play, else about 40% in.
    int64_t main_t = s.duration_ms() * 2 / 5;
    for (auto& t : shots) if (!t.label.empty()) { main_t = t.time_ms; break; }

    nlohmann::json list = nlohmann::json::array();
    std::unique_ptr<Decoder> d;
    std::string open_file;
    auto grab = [&](int64_t t, const fs::path& out, int w, int h) {
      // Find the part file that holds time t (a new part only on resolution change).
      const MediaFile* mf = &s.files.front();
      for (auto& f : s.files) if (t >= f.start_ms) mf = &f;
      if (open_file != mf->name) {
        d = std::make_unique<Decoder>();
        open_file = mf->name;
        if (!d->open(dir / widen(mf->name))) { d.reset(); return false; }
      }
      if (!d) return false;
      AVFrame* f = d->frame_at(t - mf->start_ms);
      return f && save_frame(f, out, w, h);
    };
    bool main_ok = grab(main_t, dir / L"thumb.jpg", 640, 360);
    int n = 0;
    for (auto& t : shots) {
      auto name = std::format("frames/{:02}.jpg", n);
      if (grab(t.time_ms, dir / widen(name), 320, 180)) {
        list.push_back({{"file", name}, {"time_ms", t.time_ms}, {"label", t.label}});
        ++n;
      }
    }
    s.extra["thumbs"] = list;
    if (main_ok) s.extra["thumb"] = "thumb.jpg";
    log_info("thumbnails: {} frames{}", n, main_ok ? " + tile picture" : "");
    return main_ok || n > 0;
  } catch (const std::exception& e) {
    log_warn("thumbnails failed: {}", e.what());
    return false;
  }
}

}  // namespace gl
