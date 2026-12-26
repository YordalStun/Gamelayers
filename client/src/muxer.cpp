#include "muxer.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <span>
#include "gl/limiter.h"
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
  mp4_ = path.extension() == ".mp4";
  int r = avformat_alloc_output_context2(&fmt_, nullptr, mp4_ ? "mp4" : "matroska", name.c_str());
  if (r < 0 || !fmt_) { if (err) *err = "recording: " + av_err(r); return false; }
  bool audio_seen = false;
  for (const auto& s : streams) {
    AVStream* st = avformat_new_stream(fmt_, nullptr);
    avcodec_parameters_from_context(st->codecpar, s.codec);
    st->time_base = s.codec->time_base;
    if (s.codec->codec_type == AVMEDIA_TYPE_VIDEO) st->avg_frame_rate = s.codec->framerate;
    if (mp4_) {
      st->codecpar->codec_tag = 0;
      av_dict_set(&st->metadata, "handler_name", s.title.c_str(), 0);
      // Only the video and the first sound track (the full mix) are "default": players start there.
      const bool audio = s.codec->codec_type == AVMEDIA_TYPE_AUDIO;
      st->disposition = audio && audio_seen ? 0 : AV_DISPOSITION_DEFAULT;
      audio_seen |= audio;
    }
    av_dict_set(&st->metadata, "title", s.title.c_str(), 0);
    av_dict_set(&st->metadata, "language", s.language.c_str(), 0);
  }
  av_dict_set(&fmt_->metadata, "encoder", "Lobby Tapes", 0);
  std::string why;
  if (mp4_) {
    r = file_.open(path, &why) ? 0 : AVERROR(EIO);
    fmt_->pb = file_.io();
    fmt_->flags |= AVFMT_FLAG_CUSTOM_IO;
  } else {
    r = avio_open(&fmt_->pb, name.c_str(), AVIO_FLAG_WRITE);
    if (r < 0) why = av_err(r);
  }
  if (r < 0) { if (err) *err = "open " + name + ": " + why; avformat_free_context(fmt_); fmt_ = nullptr; return false; }
  AVDictionary* opts = nullptr;
  if (mp4_) {
    av_dict_set(&opts, "movflags", "+hybrid_fragmented", 0);
    av_dict_set(&opts, "frag_duration", "1000000", 0);
    av_dict_set(&opts, "use_editlist", "1", 0);  // keep a track that starts later where it is
  } else {
    av_dict_set(&opts, "cluster_time_limit", "2000", 0);
    av_dict_set(&opts, "cluster_size_limit", "4194304", 0);
  }
  fmt_->max_interleave_delta = 2'000'000;  // never hold more than 2 s waiting for a slow track
  r = avformat_write_header(fmt_, &opts);
  av_dict_free(&opts);
  if (r < 0) {
    if (err) *err = "recording header: " + av_err(r);
    if (mp4_) file_.close();
    else avio_closep(&fmt_->pb);
    avformat_free_context(fmt_);
    fmt_ = nullptr;
    return false;
  }
  avio_flush(fmt_->pb);
  last_flush_ = steady_ms();
  failed_ = false;
  refused_ = 0;
  last_dts_.assign(streams.size(), INT64_MIN);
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
  // Times must go up. A repeated one (an encoder's hiccup) is moved on a tick rather than refused.
  if (p->dts == AV_NOPTS_VALUE) p->dts = p->pts;
  int64_t& last = last_dts_[(size_t)stream];
  if (p->dts != AV_NOPTS_VALUE) {
    if (p->dts <= last) p->dts = last + 1;
    if (p->pts == AV_NOPTS_VALUE || p->pts < p->dts) p->pts = p->dts;
    last = p->dts;
  }
  int r = av_interleaved_write_frame(fmt_, p);
  av_packet_free(&p);
  if (r == AVERROR(EINVAL) || r == AVERROR_INVALIDDATA) {  // this packet is no good; the file is fine
    if (!refused_++) log_warn("the recording refused a packet of track {}: {}", stream, av_err(r));
    return;
  }
  if (r < 0) {
    log_error("writing the recording failed: {} (disk full?)", av_err(r));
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

bool Muxer::close() {
  std::lock_guard lk(mu_);
  if (!fmt_) return true;
  av_interleaved_write_frame(fmt_, nullptr);
  if (mp4_) file_.hold_front();
  const int r = av_write_trailer(fmt_);
  bool ok = r >= 0 && !failed_;
  if (mp4_) ok = file_.finish(ok);
  else avio_closep(&fmt_->pb);
  avformat_free_context(fmt_);
  fmt_ = nullptr;
  if (!ok) log_warn("the recording file wasn't finished{}", r < 0 ? ": " + av_err(r) : "");
  return ok;
}

bool in_pieces(const fs::path& mp4) {
  // An unfinished one has its boxes in a row: moov, mdat, moof, mdat, moof... A finished one has no moof up front.
  std::ifstream f(mp4, std::ios::binary);
  uint64_t at = 0;
  for (int i = 0; i < 12 && f; ++i) {
    unsigned char h[16];
    f.seekg((std::streamoff)at);
    if (!f.read(reinterpret_cast<char*>(h), 16)) break;
    uint64_t size = (uint64_t)h[0] << 24 | (uint64_t)h[1] << 16 | (uint64_t)h[2] << 8 | h[3];
    if (std::memcmp(h + 4, "moof", 4) == 0) return true;
    if (size == 1) for (size = 0; unsigned char c : std::span(h + 8, 8)) size = size << 8 | c;
    if (size < 8) break;
    at += size;
  }
  return false;
}


std::optional<MediaInfo> probe(const fs::path& path) {
  AVFormatContext* f = nullptr;
  if (avformat_open_input(&f, u8(path).c_str(), nullptr, nullptr) < 0) return std::nullopt;
  MediaInfo mi;
  if (avformat_find_stream_info(f, nullptr) >= 0) {
    mi.streams = (int)f->nb_streams;
    if (f->duration > 0) mi.duration_ms = f->duration / 1000;
    if (const auto* c = av_dict_get(f->metadata, "comment", nullptr, 0)) mi.comment = c->value;
    for (unsigned i = 0; i < f->nb_streams; ++i) {
      auto* cp = f->streams[i]->codecpar;
      if (cp->codec_type == AVMEDIA_TYPE_AUDIO) ++mi.audio_streams;
      if (cp->codec_type == AVMEDIA_TYPE_VIDEO && mi.width == 0) {
        mi.width = cp->width;
        mi.height = cp->height;
        mi.video_codec = avcodec_get_name(cp->codec_id);
        // The average is lower when nothing moved for a while; the other one is how close two pictures can be.
        const double avg = f->streams[i]->avg_frame_rate.den ? av_q2d(f->streams[i]->avg_frame_rate) : 0;
        const double beat = f->streams[i]->r_frame_rate.den ? av_q2d(f->streams[i]->r_frame_rate) : 0;
        mi.fps = (int)std::lround(beat > avg && beat <= 240.5 ? beat : avg);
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
  bool audio_seen = false;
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
    // Only the video and the first audio track (the full mix) are "default": players start there.
    os->disposition = (t == AVMEDIA_TYPE_VIDEO || !audio_seen) ? AV_DISPOSITION_DEFAULT : 0;
    if (t == AVMEDIA_TYPE_AUDIO) audio_seen = true;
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
namespace {

// One input audio track decoded into a running buffer, for mixing.
struct MixInput {
  AVCodecContext* dec = nullptr;
  AVRational tb{};
  std::vector<float> l, r;   // samples from `base` on
  int64_t base = 0;          // clip-relative sample position of l[0]
  bool started = false;
  bool mono = false;
  float gain = 1;
  ~MixInput() { avcodec_free_context(&dec); }
  int64_t end() const { return base + (int64_t)l.size(); }
};

}  // namespace

bool cut_with_audio(const fs::path& src, const fs::path& dst, int64_t start_ms, int64_t end_ms, const AudioPlan& plan,
                    std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); return false; };
  if (end_ms <= start_ms) return fail("the clip has no length");
  if (plan.copy.empty() && plan.mix.empty() && !plan.silent) return fail("no audio chosen");
  const bool mkv = dst.extension() == L".mkv";
  AVFormatContext* in = nullptr;
  int r = avformat_open_input(&in, u8(src).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open: " + av_err(r));
  if ((r = avformat_find_stream_info(in, nullptr)) < 0) { avformat_close_input(&in); return fail("info: " + av_err(r)); }
  const int vs = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  if (vs < 0) { avformat_close_input(&in); return fail("no video in the recording"); }
  std::vector<int> audio;  // input stream index of audio track n
  for (unsigned i = 0; i < in->nb_streams; ++i)
    if (in->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) audio.push_back((int)i);
  for (int t : plan.copy) if (t < 0 || t >= (int)audio.size()) { avformat_close_input(&in); return fail("that audio track isn't in the recording"); }
  for (int t : plan.mix) if (t < 0 || t >= (int)audio.size()) { avformat_close_input(&in); return fail("that audio track isn't in the recording"); }

  const fs::path tmp = fs::path(dst.wstring() + L".part");
  AVFormatContext* out = nullptr;
  avformat_alloc_output_context2(&out, nullptr, mkv ? "matroska" : "mp4", u8(tmp).c_str());
  if (!out) { avformat_close_input(&in); return fail("mp4 context"); }
  std::vector<int> map(in->nb_streams, -1);
  auto copy_stream = [&](int i, bool def, const std::string& title) {
    auto* is = in->streams[i];
    AVStream* os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, is->codecpar);
    os->codecpar->codec_tag = 0;
    os->time_base = is->time_base;
    av_dict_copy(&os->metadata, is->metadata, 0);
    if (!title.empty()) av_dict_set(&os->metadata, "title", title.c_str(), 0);
    if (const auto* t = av_dict_get(os->metadata, "title", nullptr, 0)) av_dict_set(&os->metadata, "handler_name", t->value, 0);
    os->disposition = def ? AV_DISPOSITION_DEFAULT : 0;  // players start on the first audio track
    map[i] = os->index;
  };
  copy_stream(vs, true, "");

  // The mixed track comes first, so every player plays it by default.
  std::vector<std::unique_ptr<MixInput>> mix(in->nb_streams);
  AVCodecContext* enc = nullptr;
  int mix_out = -1;
  bool ok = true;
  std::string why;
  if (!plan.mix.empty()) {
    for (size_t k = 0; k < plan.mix.size(); ++k) {
      const int t = plan.mix[k], si = audio[t];
      if (mix[si]) continue;
      auto m = std::make_unique<MixInput>();
      const AVCodec* dc = avcodec_find_decoder(in->streams[si]->codecpar->codec_id);
      m->dec = dc ? avcodec_alloc_context3(dc) : nullptr;
      if (!m->dec || avcodec_parameters_to_context(m->dec, in->streams[si]->codecpar) < 0 || avcodec_open2(m->dec, dc, nullptr) < 0) {
        ok = false; why = "can't decode audio track " + std::to_string(t + 1); break;
      }
      m->tb = in->streams[si]->time_base;
      m->mono = std::find(plan.mono.begin(), plan.mono.end(), t) != plan.mono.end();
      if (k < plan.gain.size()) m->gain = plan.gain[k];
      mix[si] = std::move(m);
    }
    const AVCodec* ec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    enc = ok && ec ? avcodec_alloc_context3(ec) : nullptr;
    if (ok && enc) {
      enc->sample_rate = 48000;
      enc->sample_fmt = AV_SAMPLE_FMT_FLTP;
      av_channel_layout_default(&enc->ch_layout, 2);
      enc->bit_rate = 192'000;
      enc->time_base = {1, 48000};
      enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
      if ((r = avcodec_open2(enc, ec, nullptr)) < 0) { ok = false; why = "aac encoder: " + av_err(r); }
    } else if (ok) {
      ok = false; why = "no aac encoder";
    }
    if (ok) {
      AVStream* os = avformat_new_stream(out, nullptr);
      avcodec_parameters_from_context(os->codecpar, enc);
      os->time_base = {1, 48000};
      av_dict_set(&os->metadata, "title", plan.mix_title.c_str(), 0);
      av_dict_set(&os->metadata, "handler_name", plan.mix_title.c_str(), 0);
      os->disposition = AV_DISPOSITION_DEFAULT;
      mix_out = os->index;
    }
  }
  for (size_t k = 0; ok && k < plan.copy.size(); ++k)
    if (map[audio[plan.copy[k]]] < 0)
      copy_stream(audio[plan.copy[k]], mix_out < 0 && k == 0, k < plan.copy_titles.size() ? plan.copy_titles[k] : "");

  if (ok && (r = avio_open(&out->pb, u8(tmp).c_str(), AVIO_FLAG_WRITE)) < 0) { ok = false; why = "open clip: " + av_err(r); }
  if (ok) {
    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "movflags", "+faststart", 0);
    r = avformat_write_header(out, &opts);
    av_dict_free(&opts);
    if (r < 0) { ok = false; why = "header: " + av_err(r); }
  }

  const AVRational ms{1, 1000};
  const AVStream* v = in->streams[vs];
  if (ok && start_ms > 0 && av_seek_frame(in, vs, av_rescale_q(start_ms, ms, v->time_base), AVSEEK_FLAG_BACKWARD) < 0)
    av_seek_frame(in, -1, 0, AVSEEK_FLAG_BACKWARD);
  AVPacket* pkt = av_packet_alloc();
  AVFrame* fr = av_frame_alloc();
  AVFrame* ef = av_frame_alloc();
  AVPacket* ep = av_packet_alloc();
  int64_t t0_ms = -1;  // where the clip really starts (the keyframe)
  int64_t emitted = 0;
  Limiter limit;
  int64_t max_samples = INT64_MAX;  // set once t0 is known
  std::vector<int64_t> last_dts(out->nb_streams, INT64_MIN);
  std::vector<bool> done(in->nb_streams, false);

  auto drain_encoder = [&](bool flush) {
    if (flush) avcodec_send_frame(enc, nullptr);
    while (ok && avcodec_receive_packet(enc, ep) == 0) {
      av_packet_rescale_ts(ep, {1, 48000}, out->streams[mix_out]->time_base);
      ep->stream_index = mix_out;
      if ((r = av_interleaved_write_frame(out, ep)) < 0) { ok = false; why = "write: " + av_err(r); }
      av_packet_unref(ep);
    }
  };
  // Sum what every mixed track has ready (or all of it at the end) into AAC frames.
  auto emit = [&](bool final) {
    if (!enc) return;
    int64_t ready = INT64_MAX, longest = 0;
    for (auto& m : mix) if (m) { ready = std::min(ready, m->end()); longest = std::max(longest, m->end()); }
    if (final) ready = longest;
    ready = std::min(ready, max_samples);
    const int fs = enc->frame_size > 0 ? enc->frame_size : 1024;
    while (ok && ready - emitted >= (final ? 1 : fs)) {
      const int n = (int)std::min<int64_t>(fs, ready - emitted);
      ef->nb_samples = n;
      ef->format = AV_SAMPLE_FMT_FLTP;
      av_channel_layout_copy(&ef->ch_layout, &enc->ch_layout);
      ef->sample_rate = 48000;
      if (av_frame_get_buffer(ef, 0) < 0) { ok = false; why = "out of memory"; return; }
      auto* L = reinterpret_cast<float*>(ef->data[0]);
      auto* R = reinterpret_cast<float*>(ef->data[1]);
      std::fill(L, L + n, 0.f);
      std::fill(R, R + n, 0.f);
      for (auto& m : mix) {
        if (!m) continue;
        for (int i = 0; i < n; ++i) {
          const int64_t at = emitted + i - m->base;
          if (at < 0 || at >= (int64_t)m->l.size()) continue;
          L[i] += m->l[(size_t)at] * m->gain;
          R[i] += m->r[(size_t)at] * m->gain;
        }
      }
      for (int i = 0; i < n; ++i) limit.run(L[i], R[i]);
      ef->pts = emitted;
      emitted += n;
      avcodec_send_frame(enc, ef);
      av_frame_unref(ef);
      drain_encoder(false);
    }
    // Drop what's been used.
    for (auto& m : mix)
      if (m && emitted > m->base) {
        const size_t drop = (size_t)std::min<int64_t>(emitted - m->base, (int64_t)m->l.size());
        m->l.erase(m->l.begin(), m->l.begin() + drop);
        m->r.erase(m->r.begin(), m->r.begin() + drop);
        m->base += (int64_t)drop;
      }
  };
  auto take_frames = [&](MixInput& m) {
    while (avcodec_receive_frame(m.dec, fr) == 0) {
      const int64_t ts = fr->best_effort_timestamp != AV_NOPTS_VALUE ? fr->best_effort_timestamp : fr->pts;
      int64_t pos = av_rescale_q(ts == AV_NOPTS_VALUE ? 0 : ts, m.tb, {1, 48000}) - t0_ms * 48;
      const bool joined = m.started;
      if (!m.started) { m.base = std::max<int64_t>(0, pos); m.started = true; if (m.base < emitted) m.base = emitted; }
      const int ch = fr->ch_layout.nb_channels;
      const bool planar = av_sample_fmt_is_planar((AVSampleFormat)fr->format);
      if (fr->format != AV_SAMPLE_FMT_FLTP && fr->format != AV_SAMPLE_FMT_FLT) { av_frame_unref(fr); continue; }
      // Blocks follow each other exactly, but their times are rounded to whole milliseconds.
      // Going by those would cut or pad a sliver at every block, which sounds torn.
      constexpr int64_t kRounding = 960;  // 20 ms
      if (joined && std::llabs(pos - m.end()) < kRounding) pos = m.end();
      // Keep the timeline: a real gap becomes silence, an overlap is trimmed.
      if (pos > m.end()) { m.l.resize(m.l.size() + (size_t)(pos - m.end()), 0.f); m.r.resize(m.l.size(), 0.f); }
      auto sample = [&](int i, int c) {
        if (planar) return reinterpret_cast<float*>(fr->data[std::min(c, ch - 1)])[i];
        return reinterpret_cast<float*>(fr->data[0])[i * ch + std::min(c, ch - 1)];
      };
      int pick = -2;  // -2 stereo as is, -1 both sides averaged, 0/1 that side only
      if (m.mono) {
        double el = 0, er = 0;
        for (int i = 0; i < fr->nb_samples; ++i) { el += sample(i, 0) * sample(i, 0); er += sample(i, 1) * sample(i, 1); }
        pick = el > er * 4 ? 0 : er > el * 4 ? 1 : -1;
      }
      for (int i = 0; i < fr->nb_samples; ++i) {
        const int64_t at = pos + i;
        if (at < m.end()) continue;
        float a = sample(i, 0), b = sample(i, 1);
        if (pick == -1) a = b = (a + b) * 0.5f;
        else if (pick >= 0) a = b = sample(i, pick);
        m.l.push_back(a);
        m.r.push_back(b);
      }
      av_frame_unref(fr);
    }
  };

  while (ok && av_read_frame(in, pkt) >= 0) {
    const int si = pkt->stream_index;
    const bool mixed = si < (int)mix.size() && mix[si];
    const int o = si < (int)map.size() ? map[si] : -1;
    if ((o < 0 && !mixed) || done[si]) { av_packet_unref(pkt); continue; }
    const AVRational tb = in->streams[si]->time_base;
    const int64_t ts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
    const int64_t at_ms = ts == AV_NOPTS_VALUE ? 0 : av_rescale_q(ts, tb, ms);
    if (t0_ms < 0) {
      // Wait for the first video keyframe; audio before it is dropped.
      if (si != vs || !(pkt->flags & AV_PKT_FLAG_KEY)) { av_packet_unref(pkt); continue; }
      t0_ms = at_ms;
      if (end_ms != INT64_MAX) max_samples = (end_ms - t0_ms) * 48;
    }
    if (at_ms >= end_ms) {
      done[si] = true;
      av_packet_unref(pkt);
      bool all = true;
      for (unsigned i = 0; i < in->nb_streams; ++i) if ((map[i] >= 0 || mix[i]) && !done[i]) all = false;
      if (all) break;
      continue;
    }
    if (mixed) {
      if (at_ms + 100 >= t0_ms && avcodec_send_packet(mix[si]->dec, pkt) == 0) take_frames(*mix[si]);
      emit(false);
      if (o < 0) { av_packet_unref(pkt); continue; }  // otherwise it is also kept as its own track
    }
    if (at_ms < t0_ms) { av_packet_unref(pkt); continue; }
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
  if (ok && enc) {
    for (auto& m : mix) if (m) { avcodec_send_packet(m->dec, nullptr); take_frames(*m); }
    emit(true);
    drain_encoder(true);
  }
  av_packet_free(&pkt);
  av_packet_free(&ep);
  av_frame_free(&fr);
  av_frame_free(&ef);
  avcodec_free_context(&enc);
  mix.clear();
  if (ok && t0_ms < 0) { ok = false; why = "no keyframe in that part of the recording"; }
  if (ok && (r = av_write_trailer(out)) < 0) { ok = false; why = "trailer: " + av_err(r); }
  if (out->pb) avio_closep(&out->pb);
  avformat_free_context(out);
  avformat_close_input(&in);
  std::error_code ec;
  if (!ok) { fs::remove(tmp, ec); return fail(why); }
  auto mi = probe(tmp);
  const int64_t want = end_ms == INT64_MAX ? 1 : (end_ms - start_ms) / 2;
  if (!mi || mi->duration_ms < want) { fs::remove(tmp, ec); return fail("clip verify failed"); }
  fs::remove(dst, ec);
  fs::rename(tmp, dst, ec);
  if (ec) return fail("rename: " + ec.message());
  return true;
}

std::vector<double> audio_levels_db(const fs::path& file, int64_t max_ms) {
  std::vector<double> out;
  AVFormatContext* in = nullptr;
  if (avformat_open_input(&in, u8(file).c_str(), nullptr, nullptr) < 0) return out;
  if (avformat_find_stream_info(in, nullptr) < 0) { avformat_close_input(&in); return out; }
  std::vector<int> slot(in->nb_streams, -1);
  std::vector<AVCodecContext*> dec;
  std::vector<double> sum;
  std::vector<int64_t> count;
  for (unsigned i = 0; i < in->nb_streams; ++i) {
    auto* cp = in->streams[i]->codecpar;
    if (cp->codec_type != AVMEDIA_TYPE_AUDIO) { in->streams[i]->discard = AVDISCARD_ALL; continue; }  // don't read the video off the drive
    const AVCodec* c = avcodec_find_decoder(cp->codec_id);
    AVCodecContext* ctx = c ? avcodec_alloc_context3(c) : nullptr;
    if (ctx && (avcodec_parameters_to_context(ctx, cp) < 0 || avcodec_open2(ctx, c, nullptr) < 0)) avcodec_free_context(&ctx);
    slot[i] = (int)dec.size();
    dec.push_back(ctx);
    sum.push_back(0);
    count.push_back(0);
  }
  AVPacket* pkt = av_packet_alloc();
  AVFrame* fr = av_frame_alloc();
  const AVRational ms{1, 1000};
  while (av_read_frame(in, pkt) >= 0) {
    const int si = pkt->stream_index;
    const int k = si < (int)slot.size() ? slot[si] : -1;
    if (k >= 0 && dec[k]) {
      const int64_t ts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
      if (ts != AV_NOPTS_VALUE && av_rescale_q(ts, in->streams[si]->time_base, ms) > max_ms) {
        av_packet_unref(pkt);
        break;  // packets are interleaved by time: every track is past max_ms here too
      }
      if (avcodec_send_packet(dec[k], pkt) == 0)
        while (avcodec_receive_frame(dec[k], fr) == 0) {
          const int ch = fr->ch_layout.nb_channels;
          const bool planar = av_sample_fmt_is_planar((AVSampleFormat)fr->format);
          if (fr->format == AV_SAMPLE_FMT_FLTP || fr->format == AV_SAMPLE_FMT_FLT)
            for (int c = 0; c < ch; ++c)
              for (int i = 0; i < fr->nb_samples; ++i) {
                const float v = planar ? reinterpret_cast<float*>(fr->data[c])[i] : reinterpret_cast<float*>(fr->data[0])[i * ch + c];
                sum[k] += (double)v * v;
                ++count[k];
              }
          av_frame_unref(fr);
        }
    }
    av_packet_unref(pkt);
  }
  for (size_t k = 0; k < dec.size(); ++k) {
    const double rms = count[k] ? std::sqrt(sum[k] / (double)count[k]) : 0;
    out.push_back(rms > 1e-6 ? 20 * std::log10(rms) : -120.0);
    avcodec_free_context(&dec[k]);
  }
  av_packet_free(&pkt);
  av_frame_free(&fr);
  avformat_close_input(&in);
  return out;
}

std::vector<std::vector<float>> audio_envelopes(const fs::path& file, int64_t max_ms, int win_ms, int64_t from_ms) {
  std::vector<std::vector<float>> out;
  AVFormatContext* in = nullptr;
  if (avformat_open_input(&in, u8(file).c_str(), nullptr, nullptr) < 0) return out;
  if (avformat_find_stream_info(in, nullptr) < 0) { avformat_close_input(&in); return out; }
  std::vector<int> slot(in->nb_streams, -1);
  std::vector<AVCodecContext*> dec;
  std::vector<double> acc;
  std::vector<int64_t> cnt, skip;                        // skip: samples before from_ms, INT64_MIN = not known yet
  for (unsigned i = 0; i < in->nb_streams; ++i) {
    auto* cp = in->streams[i]->codecpar;
    if (cp->codec_type != AVMEDIA_TYPE_AUDIO) { in->streams[i]->discard = AVDISCARD_ALL; continue; }  // don't read the video off the drive
    const AVCodec* c = avcodec_find_decoder(cp->codec_id);
    AVCodecContext* ctx = c ? avcodec_alloc_context3(c) : nullptr;
    if (ctx && (avcodec_parameters_to_context(ctx, cp) < 0 || avcodec_open2(ctx, c, nullptr) < 0)) avcodec_free_context(&ctx);
    slot[i] = (int)dec.size();
    dec.push_back(ctx);
    out.emplace_back();
    acc.push_back(0);
    cnt.push_back(0);
    skip.push_back(from_ms > 0 ? INT64_MIN : 0);
  }
  AVPacket* pkt = av_packet_alloc();
  AVFrame* fr = av_frame_alloc();
  const AVRational ms{1, 1000};
  if (from_ms > 0) avformat_seek_file(in, -1, INT64_MIN, std::max<int64_t>(0, from_ms - 200) * 1000, from_ms * 1000, 0);
  while (av_read_frame(in, pkt) >= 0) {
    const int si = pkt->stream_index;
    const int k = si < (int)slot.size() ? slot[si] : -1;
    if (k >= 0 && dec[k]) {
      const int64_t ts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
      if (ts != AV_NOPTS_VALUE && av_rescale_q(ts, in->streams[si]->time_base, ms) > max_ms) {
        av_packet_unref(pkt);
        break;
      }
      if (avcodec_send_packet(dec[k], pkt) == 0)
        while (avcodec_receive_frame(dec[k], fr) == 0) {
          const int ch = fr->ch_layout.nb_channels;
          const bool planar = av_sample_fmt_is_planar((AVSampleFormat)fr->format);
          const int64_t per = std::max<int64_t>(1, (int64_t)fr->sample_rate * win_ms / 1000);
          if (skip[k] == INT64_MIN) {
            const int64_t at = fr->pts != AV_NOPTS_VALUE ? av_rescale_q(fr->pts, in->streams[si]->time_base, ms) : from_ms;
            skip[k] = (from_ms - at) * fr->sample_rate / 1000;
            if (skip[k] < 0) out[k].assign((size_t)((at - from_ms) / win_ms), -80.f), skip[k] = 0;  // it starts later
          }
          if (fr->format == AV_SAMPLE_FMT_FLTP || fr->format == AV_SAMPLE_FMT_FLT)
            for (int i = 0; i < fr->nb_samples; ++i) {
              if (skip[k] > 0) { --skip[k]; continue; }
              double v = 0;
              for (int c = 0; c < ch; ++c)
                v += planar ? reinterpret_cast<float*>(fr->data[c])[i] : reinterpret_cast<float*>(fr->data[0])[i * ch + c];
              v /= std::max(1, ch);
              acc[k] += v * v;
              if (++cnt[k] == per) {
                const double rms = std::sqrt(acc[k] / (double)per);
                out[k].push_back((float)std::clamp(rms > 1e-9 ? 20 * std::log10(rms) : -80.0, -80.0, 0.0));
                acc[k] = 0;
                cnt[k] = 0;
              }
            }
          av_frame_unref(fr);
        }
    }
    av_packet_unref(pkt);
  }
  for (auto*& d : dec) avcodec_free_context(&d);
  av_packet_free(&pkt);
  av_frame_free(&fr);
  avformat_close_input(&in);
  return out;
}

bool cut_clip(const fs::path& src, const fs::path& dst, int64_t start_ms, int64_t end_ms, bool all_audio,
              std::string* err) {
  AudioPlan plan;
  plan.copy = {0};
  if (all_audio) {
    plan.copy.clear();
    auto mi = probe(src);
    const int n = mi ? mi->audio_streams : 1;
    for (int i = 0; i < std::max(1, n); ++i) plan.copy.push_back(i);
  }
  return cut_with_audio(src, dst, start_ms, end_ms, plan, err);
}

}  // namespace gl
