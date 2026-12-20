#include "muxer.h"
#include <algorithm>
#include <cstdlib>
#include "gl/log.h"

namespace gl {

static std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}

bool Muxer::open(const fs::path& path, const std::vector<MuxStream>& streams, std::string* err) {
  close();
  std::lock_guard lk(mu_);
  const std::string name = u8(path);
  int r = avformat_alloc_output_context2(&fmt_, nullptr, "matroska", name.c_str());
  if (r < 0 || !fmt_) { if (err) *err = "mkv: " + av_err(r); return false; }
  for (const auto& s : streams) {
    AVStream* st = avformat_new_stream(fmt_, nullptr);
    avcodec_parameters_from_context(st->codecpar, s.codec);
    st->time_base = s.codec->time_base;
    if (s.codec->codec_type == AVMEDIA_TYPE_VIDEO) st->avg_frame_rate = s.codec->framerate;
    av_dict_set(&st->metadata, "title", s.title.c_str(), 0);
    av_dict_set(&st->metadata, "language", s.language.c_str(), 0);
  }
  av_dict_set(&fmt_->metadata, "encoder", "Game Layers", 0);
  r = avio_open(&fmt_->pb, name.c_str(), AVIO_FLAG_WRITE);
  if (r < 0) { if (err) *err = "open " + name + ": " + av_err(r); avformat_free_context(fmt_); fmt_ = nullptr; return false; }
  AVDictionary* opts = nullptr;
  av_dict_set(&opts, "cluster_time_limit", "2000", 0);
  av_dict_set(&opts, "cluster_size_limit", "4194304", 0);
  fmt_->max_interleave_delta = 2'000'000;  // never hold more than 2 s waiting for a slow track
  r = avformat_write_header(fmt_, &opts);
  av_dict_free(&opts);
  if (r < 0) {
    if (err) *err = "mkv header: " + av_err(r);
    avio_closep(&fmt_->pb);
    avformat_free_context(fmt_);
    fmt_ = nullptr;
    return false;
  }
  avio_flush(fmt_->pb);
  last_flush_ = steady_ms();
  failed_ = false;
  return true;
}

void Muxer::write(int stream, const AVPacket* in, AVRational tb, int64_t offset) {
  std::lock_guard lk(mu_);
  if (!fmt_ || failed_ || stream < 0 || stream >= (int)fmt_->nb_streams) return;
  AVPacket* p = av_packet_clone(in);
  if (!p) return;
  if (p->pts != AV_NOPTS_VALUE) p->pts -= offset;
  if (p->dts != AV_NOPTS_VALUE) p->dts -= offset;
  if ((p->dts != AV_NOPTS_VALUE ? p->dts : p->pts) < 0) { av_packet_free(&p); return; }
  p->stream_index = stream;
  av_packet_rescale_ts(p, tb, fmt_->streams[stream]->time_base);
  int r = av_interleaved_write_frame(fmt_, p);
  av_packet_free(&p);
  if (r < 0) {
    log_error("mkv write failed: {} (disk full?)", av_err(r));
    failed_ = true;
    return;
  }
  if (steady_ms() - last_flush_ >= 2000) {
    avio_flush(fmt_->pb);
    last_flush_ = steady_ms();
  }
}

int64_t Muxer::bytes() const {
  std::lock_guard lk(mu_);
  return fmt_ && fmt_->pb ? avio_tell(fmt_->pb) : 0;
}

void Muxer::close() {
  std::lock_guard lk(mu_);
  if (!fmt_) return;
  av_interleaved_write_frame(fmt_, nullptr);
  av_write_trailer(fmt_);
  avio_closep(&fmt_->pb);
  avformat_free_context(fmt_);
  fmt_ = nullptr;
}


std::optional<MediaInfo> probe(const fs::path& path) {
  AVFormatContext* f = nullptr;
  if (avformat_open_input(&f, u8(path).c_str(), nullptr, nullptr) < 0) return std::nullopt;
  MediaInfo mi;
  if (avformat_find_stream_info(f, nullptr) >= 0) {
    mi.streams = (int)f->nb_streams;
    if (f->duration > 0) mi.duration_ms = f->duration / 1000;
    for (unsigned i = 0; i < f->nb_streams; ++i) {
      auto* cp = f->streams[i]->codecpar;
      if (cp->codec_type == AVMEDIA_TYPE_VIDEO && mi.width == 0) {
        mi.width = cp->width;
        mi.height = cp->height;
        mi.video_codec = avcodec_get_name(cp->codec_id);
      }
    }
  }
  avformat_close_input(&f);
  return mi;
}

bool remux_to_mp4(const fs::path& mkv, const fs::path& mp4, std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  AVFormatContext* in = nullptr;
  int r = avformat_open_input(&in, u8(mkv).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open mkv: " + av_err(r));
  if ((r = avformat_find_stream_info(in, nullptr)) < 0) { avformat_close_input(&in); return fail("mkv info: " + av_err(r)); }

  const fs::path tmp = fs::path(mp4.wstring() + L".part");
  AVFormatContext* out = nullptr;
  avformat_alloc_output_context2(&out, nullptr, "mp4", u8(tmp).c_str());
  if (!out) { avformat_close_input(&in); return fail("mp4 context"); }
  std::vector<int> map(in->nb_streams, -1);
  for (unsigned i = 0; i < in->nb_streams; ++i) {
    auto* is = in->streams[i];
    auto t = is->codecpar->codec_type;
    if (t != AVMEDIA_TYPE_VIDEO && t != AVMEDIA_TYPE_AUDIO) continue;
    AVStream* os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, is->codecpar);
    os->codecpar->codec_tag = 0;
    os->time_base = is->time_base;
    av_dict_copy(&os->metadata, is->metadata, 0);
    if (const auto* t2 = av_dict_get(is->metadata, "title", nullptr, 0)) av_dict_set(&os->metadata, "handler_name", t2->value, 0);
    map[i] = os->index;
  }
  av_dict_copy(&out->metadata, in->metadata, 0);
  if ((r = avio_open(&out->pb, u8(tmp).c_str(), AVIO_FLAG_WRITE)) < 0) {
    avformat_free_context(out); avformat_close_input(&in); return fail("open mp4: " + av_err(r));
  }
  AVDictionary* opts = nullptr;
  av_dict_set(&opts, "movflags", "+faststart", 0);
  r = avformat_write_header(out, &opts);
  av_dict_free(&opts);
  bool ok = r >= 0;
  std::string why = ok ? "" : "mp4 header: " + av_err(r);
  AVPacket* pkt = av_packet_alloc();
  std::vector<int64_t> last_dts(out->nb_streams, INT64_MIN);
  while (ok && av_read_frame(in, pkt) >= 0) {
    int si = pkt->stream_index;
    if (si < (int)map.size() && map[si] >= 0) {
      int o = map[si];
      av_packet_rescale_ts(pkt, in->streams[si]->time_base, out->streams[o]->time_base);
      pkt->stream_index = o;
      pkt->pos = -1;
      // A crash can leave a torn last packet; MP4 refuses non-increasing dts.
      if (pkt->dts != AV_NOPTS_VALUE && pkt->dts <= last_dts[o]) { av_packet_unref(pkt); continue; }
      if (pkt->dts != AV_NOPTS_VALUE) last_dts[o] = pkt->dts;
      if ((r = av_interleaved_write_frame(out, pkt)) < 0) { ok = false; why = "mp4 write: " + av_err(r); }
    }
    av_packet_unref(pkt);
  }
  av_packet_free(&pkt);
  if (ok && (r = av_write_trailer(out)) < 0) { ok = false; why = "mp4 trailer: " + av_err(r); }
  avio_closep(&out->pb);
  avformat_free_context(out);
  const int64_t in_ms = in->duration > 0 ? in->duration / 1000 : -1;
  const int in_streams = (int)std::count_if(map.begin(), map.end(), [](int m) { return m >= 0; });
  avformat_close_input(&in);

  std::error_code ec;
  if (!ok) { fs::remove(tmp, ec); return fail(why); }
  auto mi = probe(tmp);
  if (!mi || mi->streams != in_streams) { fs::remove(tmp, ec); return fail("mp4 verify: stream count differs"); }
  // A crashed MKV has no duration header; then any non-empty MP4 passes.
  if (in_ms > 0 && std::llabs(mi->duration_ms - in_ms) > 2000) {
    fs::remove(tmp, ec);
    return fail("mp4 verify: length " + std::to_string(mi->duration_ms) + " ms vs " + std::to_string(in_ms) + " ms");
  }
  fs::rename(tmp, mp4, ec);
  if (ec) return fail("rename: " + ec.message());
  return true;
}

// Cut [start_ms, end_ms) out of a finished MP4 without re-encoding. Starts
// at the keyframe at or before start_ms (keyframes are every 2 s).
bool cut_clip(const fs::path& src, const fs::path& dst, int64_t start_ms, int64_t end_ms, bool all_audio,
              std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  if (end_ms <= start_ms) return fail("the clip has no length");
  AVFormatContext* in = nullptr;
  int r = avformat_open_input(&in, u8(src).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open: " + av_err(r));
  if ((r = avformat_find_stream_info(in, nullptr)) < 0) { avformat_close_input(&in); return fail("info: " + av_err(r)); }
  const int vs = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  if (vs < 0) { avformat_close_input(&in); return fail("no video in the recording"); }

  const fs::path tmp = fs::path(dst.wstring() + L".part");
  AVFormatContext* out = nullptr;
  avformat_alloc_output_context2(&out, nullptr, "mp4", u8(tmp).c_str());
  if (!out) { avformat_close_input(&in); return fail("mp4 context"); }
  std::vector<int> map(in->nb_streams, -1);
  bool audio_taken = false;
  for (unsigned i = 0; i < in->nb_streams; ++i) {
    auto* is = in->streams[i];
    auto t = is->codecpar->codec_type;
    if (t == AVMEDIA_TYPE_AUDIO) {
      if (audio_taken && !all_audio) continue;
      audio_taken = true;
    } else if ((int)i != vs) {
      continue;
    }
    AVStream* os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, is->codecpar);
    os->codecpar->codec_tag = 0;
    os->time_base = is->time_base;
    av_dict_copy(&os->metadata, is->metadata, 0);
    map[i] = os->index;
  }
  if ((r = avio_open(&out->pb, u8(tmp).c_str(), AVIO_FLAG_WRITE)) < 0) {
    avformat_free_context(out); avformat_close_input(&in); return fail("open clip: " + av_err(r));
  }
  AVDictionary* opts = nullptr;
  av_dict_set(&opts, "movflags", "+faststart", 0);
  r = avformat_write_header(out, &opts);
  av_dict_free(&opts);
  bool ok = r >= 0;
  std::string why = ok ? "" : "header: " + av_err(r);

  const AVRational ms{1, 1000};
  const AVStream* v = in->streams[vs];
  if (ok && av_seek_frame(in, vs, av_rescale_q(start_ms, ms, v->time_base), AVSEEK_FLAG_BACKWARD) < 0)
    av_seek_frame(in, -1, 0, AVSEEK_FLAG_BACKWARD);
  AVPacket* pkt = av_packet_alloc();
  int64_t t0_ms = -1;  // where the clip really starts (the keyframe)
  std::vector<int64_t> last_dts(out->nb_streams, INT64_MIN);
  std::vector<bool> done(in->nb_streams, false);
  while (ok && av_read_frame(in, pkt) >= 0) {
    const int si = pkt->stream_index;
    const int o = si < (int)map.size() ? map[si] : -1;
    if (o < 0 || done[si]) { av_packet_unref(pkt); continue; }
    const AVRational tb = in->streams[si]->time_base;
    const int64_t ts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
    const int64_t at_ms = ts == AV_NOPTS_VALUE ? 0 : av_rescale_q(ts, tb, ms);
    if (t0_ms < 0) {
      // Wait for the first video keyframe; audio before it is dropped.
      if (si != vs || !(pkt->flags & AV_PKT_FLAG_KEY)) { av_packet_unref(pkt); continue; }
      t0_ms = at_ms;
    }
    if (at_ms < t0_ms) { av_packet_unref(pkt); continue; }
    if (at_ms >= end_ms) {
      done[si] = true;
      av_packet_unref(pkt);
      if (std::all_of(map.begin(), map.end(), [&, i = 0](int m) mutable { return m < 0 || done[i++]; })) break;
      continue;
    }
    const int64_t off = av_rescale_q(t0_ms, ms, tb);
    if (pkt->pts != AV_NOPTS_VALUE) pkt->pts -= off;
    if (pkt->dts != AV_NOPTS_VALUE) pkt->dts -= off;
    av_packet_rescale_ts(pkt, tb, out->streams[o]->time_base);
    pkt->stream_index = o;
    pkt->pos = -1;
    if (pkt->dts != AV_NOPTS_VALUE && pkt->dts <= last_dts[o]) { av_packet_unref(pkt); continue; }
    if (pkt->dts != AV_NOPTS_VALUE) last_dts[o] = pkt->dts;
    if ((r = av_interleaved_write_frame(out, pkt)) < 0) { ok = false; why = "write: " + av_err(r); }
    av_packet_unref(pkt);
  }
  av_packet_free(&pkt);
  if (ok && t0_ms < 0) { ok = false; why = "no keyframe in that part of the recording"; }
  if (ok && (r = av_write_trailer(out)) < 0) { ok = false; why = "trailer: " + av_err(r); }
  avio_closep(&out->pb);
  avformat_free_context(out);
  avformat_close_input(&in);
  std::error_code ec;
  if (!ok) { fs::remove(tmp, ec); return fail(why); }
  auto mi = probe(tmp);
  if (!mi || mi->duration_ms < (end_ms - start_ms) / 2) { fs::remove(tmp, ec); return fail("clip verify failed"); }
  fs::remove(dst, ec);
  fs::rename(tmp, dst, ec);
  if (ec) return fail("rename: " + ec.message());
  return true;
}

}  // namespace gl
