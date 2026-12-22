#include "archive.h"
#include <algorithm>
#include <chrono>
#include <format>
#include <vector>
#include "ffmpeg.h"
#include "gl/log.h"
#include "gl/schedule.h"
#include "gl/session.h"
#include "gl/storage_policy.h"
#include "gl/util.h"
#include "guard.h"
#include "muxer.h"
#include "paths.h"

namespace gl {
namespace {

std::string u8(const fs::path& p) { return narrow(p.wstring()); }

int64_t idle_ms() {
  LASTINPUTINFO li{sizeof li};
  if (!GetLastInputInfo(&li)) return 0;
  return (int64_t)(GetTickCount() - li.dwTime);
}

// Whole-machine CPU use over a short sample, in percent.
double cpu_percent() {
  auto ticks = [](FILETIME f) { return ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime; };
  FILETIME i0, k0, u0, i1, k1, u1;
  if (!GetSystemTimes(&i0, &k0, &u0)) return 0;
  Sleep(1500);
  if (!GetSystemTimes(&i1, &k1, &u1)) return 0;
  const double idle = (double)(ticks(i1) - ticks(i0));
  const double total = (double)(ticks(k1) - ticks(k0) + ticks(u1) - ticks(u0));  // kernel includes idle
  return total > 0 ? 100.0 * (1.0 - idle / total) : 0;
}

double age_days(const Session& s) {
  auto t = parse_utc_iso(s.started_utc);
  return t ? (unix_ms() - *t) / 86'400'000.0 : 0;
}

uint64_t dir_bytes(const fs::path& p) {
  uint64_t n = 0;
  std::error_code ec;
  for (auto& e : fs::recursive_directory_iterator(p, ec))
    if (e.is_regular_file(ec)) n += e.file_size(ec);
  return n;
}

AVPixelFormat pick_d3d11(AVCodecContext*, const AVPixelFormat* f) {
  for (const AVPixelFormat* p = f; *p != AV_PIX_FMT_NONE; ++p)
    if (*p == AV_PIX_FMT_D3D11) return *p;
  return f[0];
}

bool compress_impl(const fs::path& src, const fs::path& dst, const std::string& codec, int cq, bool use_gpu_decode,
                   const std::function<bool()>& cancel, const std::function<void(double)>& progress, std::string* err,
                   bool* decode_failed) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  AVFormatContext* in = nullptr;
  AVFormatContext* out = nullptr;
  AVCodecContext* dec = nullptr;
  AVCodecContext* enc = nullptr;
  AVBufferRef* hwdev = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVPacket* opkt = av_packet_alloc();
  AVFrame* frm = av_frame_alloc();
  std::vector<AVPacket*> held;  // audio read before the encoder (and header) exist
  struct Cleanup {
    std::function<void()> f;
    ~Cleanup() { f(); }
  } cleanup{[&] {
    for (auto* p : held) av_packet_free(&p);
    av_frame_free(&frm);
    av_packet_free(&opkt);
    av_packet_free(&pkt);
    avcodec_free_context(&enc);
    avcodec_free_context(&dec);
    av_buffer_unref(&hwdev);
    if (out) {
      if (out->pb) avio_closep(&out->pb);
      avformat_free_context(out);
    }
    avformat_close_input(&in);
  }};

  int r = avformat_open_input(&in, u8(src).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open: " + av_err(r));
  if ((r = avformat_find_stream_info(in, nullptr)) < 0) return fail("info: " + av_err(r));
  const AVCodec* dc = nullptr;
  const int vs = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, &dc, 0);
  if (vs < 0 || !dc) return fail("no video stream this build can decode");
  AVStream* ivs = in->streams[vs];
  dec = avcodec_alloc_context3(dc);
  avcodec_parameters_to_context(dec, ivs->codecpar);
  dec->pkt_timebase = ivs->time_base;
  if (use_gpu_decode && av_hwdevice_ctx_create(&hwdev, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0) >= 0) {
    dec->hw_device_ctx = av_buffer_ref(hwdev);
    dec->get_format = pick_d3d11;
    dec->extra_hw_frames = 24;  // the encoder holds some frames while the decoder keeps going
  } else {
    dec->thread_count = 0;
  }
  if ((r = avcodec_open2(dec, dc, nullptr)) < 0) return fail("decoder: " + av_err(r));

  const AVCodec* ec = avcodec_find_encoder_by_name((codec + "_nvenc").c_str());
  if (!ec) return fail(codec + "_nvenc is not in this build");

  avformat_alloc_output_context2(&out, nullptr, "mp4", u8(dst).c_str());
  if (!out) return fail("mp4 context");
  AVStream* ovs = avformat_new_stream(out, nullptr);
  std::vector<int> amap(in->nb_streams, -1);
  for (unsigned i = 0; i < in->nb_streams; ++i) {
    auto* is = in->streams[i];
    if (is->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) continue;
    AVStream* os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, is->codecpar);
    os->codecpar->codec_tag = 0;
    os->time_base = is->time_base;
    av_dict_copy(&os->metadata, is->metadata, 0);
    amap[i] = os->index;
  }
  av_dict_copy(&ovs->metadata, ivs->metadata, 0);
  av_dict_copy(&out->metadata, in->metadata, 0);
  if ((r = avio_open(&out->pb, u8(dst).c_str(), AVIO_FLAG_WRITE)) < 0) return fail("open output: " + av_err(r));

  bool header = false;
  const int64_t dur_us = in->duration > 0 ? in->duration : 1;
  auto write_audio = [&](AVPacket* p) {
    const int o = amap[p->stream_index];
    av_packet_rescale_ts(p, in->streams[p->stream_index]->time_base, out->streams[o]->time_base);
    p->stream_index = o;
    p->pos = -1;
    return av_interleaved_write_frame(out, p);
  };
  auto drain = [&]() -> bool {
    while (true) {
      int rr = avcodec_receive_packet(enc, opkt);
      if (rr == AVERROR(EAGAIN) || rr == AVERROR_EOF) return true;
      if (rr < 0) { fail("encode: " + av_err(rr)); return false; }
      av_packet_rescale_ts(opkt, enc->time_base, ovs->time_base);
      opkt->stream_index = ovs->index;
      if ((rr = av_interleaved_write_frame(out, opkt)) < 0) { fail("write: " + av_err(rr)); return false; }
    }
  };
  auto open_encoder = [&](AVFrame* f) -> bool {
    enc = avcodec_alloc_context3(ec);
    enc->width = f->width;
    enc->height = f->height;
    enc->time_base = ivs->time_base;
    enc->framerate = ivs->avg_frame_rate.num ? ivs->avg_frame_rate : AVRational{60, 1};
    enc->sample_aspect_ratio = f->sample_aspect_ratio;
    enc->gop_size = std::max(1, (int)(av_q2d(enc->framerate) * 2));
    enc->max_b_frames = 0;
    enc->color_range = f->color_range;
    enc->colorspace = f->colorspace;
    enc->color_primaries = f->color_primaries;
    enc->color_trc = f->color_trc;
    if (f->format == AV_PIX_FMT_D3D11 && f->hw_frames_ctx) {
      enc->pix_fmt = AV_PIX_FMT_D3D11;
      enc->hw_frames_ctx = av_buffer_ref(f->hw_frames_ctx);
    } else if (f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_NV12) {
      enc->pix_fmt = (AVPixelFormat)f->format;
    } else {
      fail("unsupported pixel format");
      return false;
    }
    if (out->oformat->flags & AVFMT_GLOBALHEADER) enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    AVDictionary* o = nullptr;
    av_dict_set(&o, "preset", "p5", 0);
    av_dict_set(&o, "tune", "hq", 0);
    av_dict_set(&o, "rc", "vbr", 0);
    av_dict_set_int(&o, "cq", cq, 0);
    av_dict_set_int(&o, "b", 0, 0);
    int rr = avcodec_open2(enc, ec, &o);
    av_dict_free(&o);
    if (rr < 0) { fail("encoder: " + av_err(rr)); return false; }
    avcodec_parameters_from_context(ovs->codecpar, enc);
    ovs->time_base = enc->time_base;
    AVDictionary* mo = nullptr;
    av_dict_set(&mo, "movflags", "+faststart", 0);
    rr = avformat_write_header(out, &mo);
    av_dict_free(&mo);
    if (rr < 0) { fail("header: " + av_err(rr)); return false; }
    header = true;
    for (auto* p : held) {
      write_audio(p);
      av_packet_free(&p);
    }
    held.clear();
    return true;
  };
  auto on_frame = [&](AVFrame* f) -> bool {
    if (!enc && !open_encoder(f)) return false;
    f->pts = f->best_effort_timestamp;
    f->pict_type = AV_PICTURE_TYPE_NONE;
    int rr = avcodec_send_frame(enc, f);
    av_frame_unref(f);
    if (rr < 0) { fail("encode: " + av_err(rr)); return false; }
    return drain();
  };
  auto receive = [&]() -> bool {
    while (true) {
      int rr = avcodec_receive_frame(dec, frm);
      if (rr == AVERROR(EAGAIN) || rr == AVERROR_EOF) return true;
      if (rr < 0) {
        if (decode_failed) *decode_failed = !enc;  // failed before any frame: retry without the GPU decoder
        fail("decode: " + av_err(rr));
        return false;
      }
      if (!on_frame(frm)) return false;
    }
  };

  int64_t last_progress = 0;
  while ((r = av_read_frame(in, pkt)) >= 0) {
    if (cancel && cancel()) { av_packet_unref(pkt); return fail("cancelled"); }
    const int si = pkt->stream_index;
    if (si == vs) {
      if (pkt->pts != AV_NOPTS_VALUE && progress && steady_ms() - last_progress > 1000) {
        last_progress = steady_ms();
        progress(std::clamp(av_rescale_q(pkt->pts, ivs->time_base, AVRational{1, AV_TIME_BASE}) / (double)dur_us, 0.0, 1.0));
      }
      int rr = avcodec_send_packet(dec, pkt);
      av_packet_unref(pkt);
      if (rr < 0 && rr != AVERROR(EAGAIN)) {
        if (decode_failed) *decode_failed = !enc;
        return fail("decode: " + av_err(rr));
      }
      if (!receive()) return false;
    } else if (si < (int)amap.size() && amap[si] >= 0) {
      if (!header) held.push_back(av_packet_clone(pkt));
      else write_audio(pkt);
      av_packet_unref(pkt);
    } else {
      av_packet_unref(pkt);
    }
  }
  avcodec_send_packet(dec, nullptr);
  if (!receive()) return false;
  if (!enc) return fail("no video frames decoded");
  avcodec_send_frame(enc, nullptr);
  if (!drain()) return false;
  if ((r = av_write_trailer(out)) < 0) return fail("trailer: " + av_err(r));
  return true;
}

}  // namespace

bool compress_video(const fs::path& src, const fs::path& dst, const std::string& codec, int cq,
                    const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                    std::string* err) {
  bool decode_failed = false;
  bool ok = compress_impl(src, dst, codec, cq, true, cancel, progress, err, &decode_failed);
  if (!ok && decode_failed) {
    log_warn("archive: GPU decoding failed ({}), trying the CPU decoder", err ? *err : "");
    std::error_code ec;
    fs::remove(dst, ec);
    ok = compress_impl(src, dst, codec, cq, false, cancel, progress, err, nullptr);
  }
  if (!ok) {
    std::error_code ec;
    fs::remove(dst, ec);
  }
  return ok;
}

// ---------------------------------------------------------------- worker

void ArchiveWorker::start(HWND notify, const Config& cfg) {
  notify_ = notify;
  cfg_ = cfg;
  stop_ = false;
  th_ = std::thread([this] { guarded("storage and compression", [this] { run(); }); });
}

void ArchiveWorker::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  abort_ = true;
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void ArchiveWorker::set_config(const Config& cfg) {
  {
    std::lock_guard lk(mu_);
    cfg_ = cfg;
  }
  wake();
}

void ArchiveWorker::wake() {
  {
    std::lock_guard lk(mu_);
    woken_ = true;
  }
  cv_.notify_all();
}

std::string ArchiveWorker::status() const {
  std::lock_guard lk(mu_);
  return status_;
}

void ArchiveWorker::set_status(std::string s) {
  std::lock_guard lk(mu_);
  status_ = std::move(s);
}

void ArchiveWorker::note(const std::wstring& s) {
  auto* m = new std::wstring(s);
  if (!notify_ || !PostMessageW(notify_, WM_ARCHIVE_NOTE, 0, reinterpret_cast<LPARAM>(m))) delete m;
}

void ArchiveWorker::run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  // First pass a minute after start, so start-up stays quick.
  bool first = true;
  int64_t last_over_cap_note = 0;
  while (true) {
    Config c;
    {
      std::unique_lock lk(mu_);
      cv_.wait_for(lk, first ? std::chrono::minutes(1) : std::chrono::minutes(5), [&] { return stop_ || woken_; });
      if (stop_) break;
      woken_ = false;
      c = cfg_;
    }
    first = false;
    abort_ = false;
    enforce_cap(c);
    (void)last_over_cap_note;

    if (!c.archive_enabled || in_game_) continue;
    auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm lt{};
    localtime_s(&lt, &t);
    ArchiveGate g;
    g.cpu_limit = c.archive_cpu_idle;
    g.gpu_limit = c.archive_gpu_idle;
    g.window_start = parse_hhmm(c.archive_window_start).value_or(60);
    g.window_end = parse_hhmm(c.archive_window_end).value_or(420);
    const int now_min = lt.tm_hour * 60 + lt.tm_min;
    if (!in_window(now_min, g.window_start, g.window_end)) continue;
    if (idle_ms() < 10 * 60'000) { set_status("Compression waits until you're away"); continue; }
    if (!archive_may_run(g, cpu_percent(), 0, now_min, in_game_)) { set_status("Compression waits: the PC is busy"); continue; }
    // One recording at a time; check the conditions again between them.
    while (!stop_ && !abort_ && compress_one(c)) {
    }
  }
  CoUninitialize();
}

void ArchiveWorker::enforce_cap(const Config& c) {
  const fs::path root = paths::recordings(c);
  std::vector<StoredSession> list;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(root, ec)) {
    if (!e.is_directory()) continue;
    auto s = load_session(e.path() / L"session.json");
    if (!s) continue;
    StoredSession ss;
    ss.id = narrow(e.path().filename().wstring());
    ss.bytes = dir_bytes(e.path());
    ss.age_days = age_days(*s);
    // Never remove a recording from the last day automatically.
    ss.kept = s->kept || ss.age_days < 1.0;
    ss.recording = s->state == SessionState::Recording;
    ss.archived = s->extra.contains("archive");
    list.push_back(ss);
  }
  const uint64_t cap = (uint64_t)std::max(1, c.storage_cap_gb) * 1024ULL * 1024 * 1024;
  auto plan = plan_cleanup(list, cap);
  if (plan.remove.empty()) return;
  int n = 0;
  for (auto& id : plan.remove) {
    fs::remove_all(root / widen(id), ec);
    if (!ec) {
      ++n;
      log_info("storage: removed {} to stay under the {} GB cap", id, c.storage_cap_gb);
    } else {
      log_warn("storage: couldn't remove {}: {}", id, ec.message());
    }
  }
  if (n)
    note(std::format(L"Removed {} old recording{} ({}) to stay under your {} GB cap. Use Keep in the Library to protect one.",
                     n, n == 1 ? L"" : L"s", widen(format_bytes(plan.bytes_before - plan.bytes_after)), c.storage_cap_gb));
}

bool ArchiveWorker::compress_one(const Config& c) {
  const fs::path root = paths::recordings(c);
  // Oldest eligible recording first.
  struct Cand { fs::path dir; Session s; double age; };
  std::vector<Cand> cands;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(root, ec)) {
    if (!e.is_directory()) continue;
    auto s = load_session(e.path() / L"session.json");
    if (!s || s->kept || s->state == SessionState::Recording || s->extra.contains("archive") || s->files.empty()) continue;
    const double a = age_days(*s);
    if (a < c.retention_days) continue;
    cands.push_back({e.path(), *s, a});
  }
  if (cands.empty()) { set_status(""); return false; }
  std::sort(cands.begin(), cands.end(), [](auto& a, auto& b) { return a.age > b.age; });
  Cand& cd = cands.front();

  uint64_t before = 0, after = 0;
  for (auto& f : cd.s.files) {
    const fs::path src = cd.dir / widen(f.name);
    if (!fs::exists(src, ec) || src.extension() != ".mp4") continue;
    const fs::path tmp = cd.dir / (src.stem().wstring() + L".compressing.mp4");
    std::string err;
    log_info("archive: compressing {} to {}", u8(src), c.archive_codec);
    const auto cancel = [&] { return stop_ || abort_ || in_game_ || idle_ms() < 30'000; };
    bool ok = compress_video(src, tmp, c.archive_codec, c.archive_quality, cancel,
                             [&](double p) { set_status(std::format("Compressing {}: {}%", cd.s.game_name, (int)(p * 100))); },
                             &err);
    if (!ok) {
      set_status("");
      if (err != "cancelled") {
        log_warn("archive: {} failed: {}", u8(src), err);
        // Don't try this one every night if it can't work (e.g. no NVENC on this PC).
        auto s = load_session(cd.dir / L"session.json");
        if (s) {
          s->extra["archive"] = {{"failed", err}, {"at", utc_iso(unix_ms())}};
          save_session(cd.dir / L"session.json", *s);
        }
      }
      return false;
    }
    // Check before the original goes: same tracks, same length, and actually smaller.
    auto a = probe(src), b = probe(tmp);
    const uint64_t sa = fs::file_size(src, ec), sb = fs::file_size(tmp, ec);
    if (!a || !b || a->streams != b->streams || std::llabs(a->duration_ms - b->duration_ms) > 2000 || sb >= sa) {
      fs::remove(tmp, ec);
      log_warn("archive: result for {} didn't check out (or wasn't smaller); original kept", u8(src));
      auto s = load_session(cd.dir / L"session.json");
      if (s) {
        s->extra["archive"] = {{"skipped", "not smaller"}, {"at", utc_iso(unix_ms())}};
        save_session(cd.dir / L"session.json", *s);
      }
      return true;
    }
    const fs::path orig = cd.dir / (src.filename().wstring() + L".orig");
    fs::rename(src, orig, ec);
    if (ec) { fs::remove(tmp, ec); return false; }
    fs::rename(tmp, src, ec);
    if (ec) { fs::rename(orig, src, ec); return false; }
    fs::remove(orig, ec);
    before += sa;
    after += sb;
  }
  auto s = load_session(cd.dir / L"session.json");
  if (s) {
    s->extra["archive"] = {{"codec", c.archive_codec}, {"quality", c.archive_quality}, {"from_bytes", before},
                           {"to_bytes", after}, {"at", utc_iso(unix_ms())}};
    save_session(cd.dir / L"session.json", *s);
  }
  log_info("archive: {} {} -> {}", cd.s.id, format_bytes(before), format_bytes(after));
  set_status(std::format("Compressed {} ({} \u2192 {})", cd.s.game_name, format_bytes(before), format_bytes(after)));
  return true;
}

}  // namespace gl
