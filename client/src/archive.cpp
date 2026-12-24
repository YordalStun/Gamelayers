#include "archive.h"
#include "matches.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <format>
#include <vector>
#include "ffmpeg.h"
#include "gl/benchmark.h"
#include "gl/lan.h"
#include "gl/log.h"
#include "gl/schedule.h"
#include "gl/session.h"
#include "gl/storage_policy.h"
#include "gl/util.h"
#include "guard.h"
#include "muxer.h"
#include "paths.h"

using Microsoft::WRL::ComPtr;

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

enum class Failed { No, Decoder, Encoder, Other };  // Decoder / Encoder: before anything was written

// Encoders for the processor, for PCs whose graphics card can't make this format.
const char* software_encoder(const std::string& codec) {
  return codec == "av1" ? "libsvtav1" : codec == "vvc" ? "libvvenc" : nullptr;
}

bool compress_impl(const fs::path& src, const fs::path& dst, const std::string& encoder, int cq, bool use_gpu_decode,
                   const std::function<bool()>& cancel, const std::function<void(double)>& progress, std::string* err,
                   Failed* failed, CompressStats* stats) {
  const bool software = encoder.starts_with("lib");
  *failed = Failed::Other;
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  AVFormatContext* in = nullptr;
  AVFormatContext* out = nullptr;
  AVCodecContext* dec = nullptr;
  AVCodecContext* enc = nullptr;
  AVBufferRef* hwdev = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVPacket* opkt = av_packet_alloc();
  AVFrame* frm = av_frame_alloc();
  AVFrame* conv = nullptr;       // the encoder's own pixel format, when it differs
  SwsContext* sws = nullptr;
  std::vector<AVPacket*> held;  // audio read before the encoder (and header) exist
  struct Cleanup {
    std::function<void()> f;
    ~Cleanup() { f(); }
  } cleanup{[&] {
    for (auto* p : held) av_packet_free(&p);
    av_frame_free(&frm);
    av_frame_free(&conv);
    sws_freeContext(sws);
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

  const AVCodec* ec = avcodec_find_encoder_by_name(encoder.c_str());
  if (!ec) { *failed = Failed::Encoder; return fail(encoder + " is not in this build"); }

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
    if (software) {
      // These want whole frame numbers for times; recordings run at a fixed rate.
      const int fps = std::max(1, (int)std::lround(av_q2d(enc->framerate)));
      enc->framerate = {fps, 1};
      enc->time_base = {1, fps};
      enc->pix_fmt = encoder == "libvvenc" ? AV_PIX_FMT_YUV420P10 : AV_PIX_FMT_YUV420P;
      if (f->format != enc->pix_fmt) {
        sws = sws_getContext(f->width, f->height, (AVPixelFormat)f->format, f->width, f->height, enc->pix_fmt,
                             SWS_POINT, nullptr, nullptr, nullptr);
        if (!sws) { fail("unsupported pixel format"); return false; }
      }
    } else if (f->format == AV_PIX_FMT_D3D11 && f->hw_frames_ctx) {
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
    if (encoder == "libsvtav1") {
      av_dict_set(&o, "preset", "8", 0);
      av_dict_set_int(&o, "crf", std::clamp(cq + 5, 1, 63), 0);  // about the same look as NVENC's cq
    } else if (encoder == "libvvenc") {
      av_dict_set(&o, "preset", "faster", 0);
      av_dict_set_int(&o, "qp", std::clamp(cq + 2, 1, 63), 0);
    } else {
      av_dict_set(&o, "preset", "p5", 0);
      av_dict_set(&o, "tune", "hq", 0);
      av_dict_set(&o, "rc", "vbr", 0);
      av_dict_set_int(&o, "cq", cq, 0);
      av_dict_set_int(&o, "b", 0, 0);
    }
    int rr = avcodec_open2(enc, ec, &o);
    av_dict_free(&o);
    if (rr < 0) { *failed = Failed::Encoder; fail("encoder: " + av_err(rr)); return false; }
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
  int64_t first_pts = AV_NOPTS_VALUE, last_pts = AV_NOPTS_VALUE, src_last = 0;
  auto on_frame = [&](AVFrame* f) -> bool {
    if (!enc && !open_encoder(f)) return false;
    f->pts = f->best_effort_timestamp;
    f->pict_type = AV_PICTURE_TYPE_NONE;
    if (first_pts == AV_NOPTS_VALUE) first_pts = f->pts;
    src_last = f->pts;
    if (software) {
      const int64_t n = av_rescale_q(f->pts, ivs->time_base, enc->time_base);
      if (last_pts != AV_NOPTS_VALUE && n <= last_pts) { av_frame_unref(f); return true; }
      last_pts = n;
      if (sws) {
        if (!conv) conv = av_frame_alloc();
        av_frame_unref(conv);
        conv->format = enc->pix_fmt;
        conv->width = f->width;
        conv->height = f->height;
        int rr = av_frame_get_buffer(conv, 0);
        if (rr >= 0) rr = av_frame_copy_props(conv, f);
        if (rr >= 0) rr = sws_scale(sws, f->data, f->linesize, 0, f->height, conv->data, conv->linesize);
        av_frame_unref(f);
        if (rr < 0) { fail("convert: " + av_err(rr)); return false; }
        f = conv;
      }
      f->pts = n;
      f->duration = 1;
    }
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
        if (!enc) *failed = Failed::Decoder;  // failed before any frame: retry without the GPU decoder
        fail("decode: " + av_err(rr));
        return false;
      }
      if (!on_frame(frm)) return false;
    }
  };

  int64_t last_progress = 0;
  const int64_t began = steady_ms();
  while ((r = av_read_frame(in, pkt)) >= 0) {
    if (stats && stats->max_s > 0 && steady_ms() - began > stats->max_s * 1000) { av_packet_unref(pkt); break; }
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
        if (!enc) *failed = Failed::Decoder;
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
  if (stats) {
    stats->encoder = encoder;
    stats->hw_encoder = !software;
    stats->took_s = (steady_ms() - began) / 1000.0;
    stats->video_s = first_pts == AV_NOPTS_VALUE ? 0 : (src_last - first_pts) * av_q2d(ivs->time_base) + 1 / av_q2d(enc->framerate);
  }
  *failed = Failed::No;
  return true;
}

}  // namespace

bool compress_video(const fs::path& src, const fs::path& dst, const std::string& codec, int cq,
                    const std::function<bool()>& cancel, const std::function<void(double)>& progress,
                    std::string* err, CompressStats* stats) {
  struct Try { std::string encoder; bool gpu_decode; };
  std::vector<Try> tries;
  if (codec != "vvc") tries = {{codec + "_nvenc", true}, {codec + "_nvenc", false}};
  if (const char* sw = software_encoder(codec)) tries.push_back({sw, false});
  std::string why = "nothing here can make " + codec;
  Failed failed = Failed::No;
  for (size_t i = 0; i < tries.size(); ++i) {
    // A second go with the CPU decoder only helps when the decoder was the problem.
    if (i > 0 && failed == Failed::Encoder && tries[i].encoder == tries[i - 1].encoder) continue;
    if (compress_impl(src, dst, tries[i].encoder, cq, tries[i].gpu_decode, cancel, progress, &why, &failed, stats)) return true;
    std::error_code ec;
    fs::remove(dst, ec);
    if (failed == Failed::Other) break;  // cancelled, a full drive, a broken recording: another encoder won't help
    log_info("archive: {}{}: {}", tries[i].encoder, tries[i].gpu_decode ? " with the GPU decoder" : "", why);
  }
  if (err) *err = why;
  return false;
}

bool windows_can_play(const fs::path& file) {
  if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return false;
  bool ok = false;
  {
    ComPtr<IMFAttributes> at;
    ComPtr<IMFSourceReader> rd;
    ComPtr<IMFMediaType> want;
    constexpr DWORD kVideo = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    MFCreateAttributes(&at, 1);
    if (at) at->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    if (SUCCEEDED(MFCreateSourceReaderFromURL(file.c_str(), at.Get(), &rd)) && SUCCEEDED(MFCreateMediaType(&want))) {
      want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
      want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
      if (SUCCEEDED(rd->SetCurrentMediaType(kVideo, nullptr, want.Get())))
        for (int i = 0; i < 40 && !ok; ++i) {
          DWORD flags = 0;
          LONGLONG t = 0;
          ComPtr<IMFSample> s;
          if (FAILED(rd->ReadSample(kVideo, 0, nullptr, &flags, &t, &s)) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) break;
          ok = s != nullptr;
        }
    }
  }
  MFShutdown();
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
    keep_to_limits(c);

    if ((!c.archive_enabled && c.archive_dir.empty()) || in_game_) continue;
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
    if (idle_ms() < 10 * 60'000) { set_status(c.archive_enabled ? "Compression waits until you're away" : ""); continue; }
    if (!archive_may_run(g, cpu_percent(), 0, now_min, in_game_)) { set_status(c.archive_enabled ? "Compression waits: the PC is busy" : ""); continue; }
    // One recording at a time; check the conditions again between them.
    while (!stop_ && !abort_ && ((c.archive_enabled && compress_one(c)) || move_one(c))) {
    }
  }
  CoUninitialize();
}

namespace {
constexpr uint64_t kGB = 1024ULL * 1024 * 1024;
constexpr uint64_t kSpare = 5 * kGB;  // never fill a drive to the last byte

std::vector<StoredSession> stored(const fs::path& folder) {
  std::vector<StoredSession> list;
  for (auto& dir : match_dirs({folder})) {
    auto s = load_session(dir / L"session.json");
    if (!s) continue;
    StoredSession ss;
    ss.id = narrow(dir.filename().wstring());
    ss.bytes = dir_bytes(dir);
    ss.age_days = age_days(*s);
    // Never remove a recording from the last day automatically.
    ss.kept = s->kept || ss.age_days < 1.0;
    ss.recording = s->state == SessionState::Recording || waits_for_lan(*s, unix_ms());
    ss.archived = s->extra.contains("archive");
    list.push_back(ss);
  }
  return list;
}

uint64_t drive_free(const fs::path& p) {
  std::error_code ec;
  const auto s = fs::space(p, ec);
  return ec ? 0 : (uint64_t)s.available;
}

// What can still go into the archive's drive.
uint64_t archive_room(const fs::path& main, const fs::path& arch) {
  if (same_volume(main, arch)) return UINT64_MAX;
  const uint64_t f = drive_free(arch);
  return f > kSpare ? f - kSpare : 0;
}
}  // namespace

void ArchiveWorker::keep_to_limits(const Config& c) {
  const fs::path main = paths::recordings(c), arch = paths::archive(c);
  const bool two = !c.archive_dir.empty() && c.archive_dir != c.recordings_dir;
  std::vector<SpaceStep> steps;
  if (two && !arch.empty() && !in_game_) {
    finish_moves(main, arch);
    steps = plan_space(stored(main), stored(arch), {(uint64_t)std::max(1, c.storage_cap_gb) * kGB, (uint64_t)std::max(0, c.archive_cap_gb) * kGB, archive_room(main, arch)});
  } else {
    // Old matches should move, but can't right now (you're playing, or that drive isn't there): then they
    // wait, unless this drive is nearly full.
    if (two && drive_free(main) > kSpare) return;
    for (auto& id : plan_cleanup(stored(main), (uint64_t)std::max(1, c.storage_cap_gb) * kGB).remove) steps.push_back({SpaceStep::Do::RemoveMain, id});
  }
  int n = 0;
  uint64_t bytes = 0;
  bool moved = false, from_archive = false;
  for (auto& st : steps) {
    if (stop_) break;
    const bool old = st.what == SpaceStep::Do::RemoveArchived;
    const fs::path dir = (old ? arch : main) / widen(st.id);
    if (st.what == SpaceStep::Do::Move) {
      std::string err;
      if (move_match(dir, arch, [this] { return stop_ || in_game_; }, &err)) {
        moved = true;
        log_info("storage: moved {} to the archive to stay under the {} GB cap", st.id, c.storage_cap_gb);
      } else {
        log_info("storage: {} couldn't move to the archive yet: {}", st.id, err);
      }
      continue;
    }
    const uint64_t size = dir_bytes(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (!ec) {
      ++n;
      bytes += size;
      from_archive |= old;
      log_info("storage: removed {} to stay under the {} GB cap", st.id, old && c.archive_cap_gb ? c.archive_cap_gb : c.storage_cap_gb);
    } else {
      log_warn("storage: couldn't remove {}: {}", st.id, ec.message());
    }
  }
  if (n)
    note(std::format(L"Removed {} old recording{} ({}) to stay under your {} GB {}. Use Keep in the Library to protect one.", n, n == 1 ? L"" : L"s",
                     widen(format_bytes(bytes)), from_archive && c.archive_cap_gb ? c.archive_cap_gb : c.storage_cap_gb, from_archive && c.archive_cap_gb ? L"archive cap" : L"cap"));
  else if (moved)
    tell_moved();
}

// Old enough, and as small as it gets: off to the archive with it. One at a time.
bool ArchiveWorker::move_one(const Config& c) {
  const fs::path main = paths::recordings(c), arch = paths::archive(c);
  if (arch.empty() || stop_ || abort_ || in_game_) return false;
  auto dirs = match_dirs({main});
  uint64_t held = 0;
  bool counted = false;
  for (auto it = dirs.rbegin(); it != dirs.rend(); ++it) {  // oldest first
    auto s = load_session(*it / L"session.json");
    if (!s || s->kept || s->state == SessionState::Recording || s->files.empty() || age_days(*s) < c.retention_days || waits_for_lan(*s, unix_ms())) continue;
    if (c.archive_enabled && !s->extra.contains("archive")) continue;  // it's shrunk first
    if (!counted) for (auto& x : stored(arch)) held += x.bytes;
    counted = true;
    const uint64_t size = dir_bytes(*it);
    if (c.archive_cap_gb && held + size > (uint64_t)c.archive_cap_gb * kGB) continue;
    if (const uint64_t room = archive_room(main, arch); room != UINT64_MAX && size > room) continue;
    set_status(std::format("Moving {} to the archive", s->game_name));
    std::string err;
    const bool ok = move_match(*it, arch, [this] { return stop_ || abort_ || in_game_ || idle_ms() < 30'000; }, &err);
    set_status("");
    if (ok) {
      log_info("storage: moved {} to the archive", narrow(it->filename().wstring()));
      tell_moved();
      return true;
    }
    if (err == "cancelled") return false;
    log_info("storage: {} couldn't move to the archive yet: {}", narrow(it->filename().wstring()), err);
  }
  return false;
}

void ArchiveWorker::tell_moved() {
  if (notify_) PostMessageW(notify_, WM_ARCHIVE_MOVED, 0, 0);
}

bool ArchiveWorker::compress_one(const Config& c) {
  if (c.archive_codec == unplayable_) return false;
  // Oldest eligible recording first. Some reach the archive before they are shrunk, when room was needed.
  struct Cand { fs::path dir; Session s; double age; };
  std::vector<Cand> cands;
  std::error_code ec;
  for (auto& dir : match_dirs(paths::matches(c))) {
    auto s = load_session(dir / L"session.json");
    if (!s || s->kept || s->state == SessionState::Recording || s->files.empty() || waits_for_lan(*s, unix_ms())) continue;
    if (s->extra.contains("archive")) {
      // Done or given up on, unless it was only this format that wouldn't play and there's a new choice now.
      const auto& a = s->extra["archive"];
      if (!a.is_object() || !a.contains("tried") || a["tried"] == c.archive_codec) continue;
    }
    const double a = age_days(*s);
    if (a < c.retention_days) continue;
    cands.push_back({dir, *s, a});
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
    // And never swap a match for one this PC can't show (AV1 needs an add-on on some, H.266 on most).
    if (!windows_can_play(tmp)) {
      fs::remove(tmp, ec);
      log_warn("archive: Windows can't play {} here; original kept", c.archive_codec);
      unplayable_ = c.archive_codec;
      set_status(std::format("This PC can't play {}, so old recordings stay as they are", codec_name(c.archive_codec)));
      auto s = load_session(cd.dir / L"session.json");
      if (s) {
        s->extra["archive"] = {{"skipped", "can't be played on this PC"}, {"tried", c.archive_codec}, {"at", utc_iso(unix_ms())}};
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
