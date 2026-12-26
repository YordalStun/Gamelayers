#include "selftest_clip.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <vector>
#include "audio_encoder.h"
#include "clip_render.h"
#include "clip_sound.h"
#include "crew.h"
#include "crew_hub.h"
#include "ffmpeg.h"
#include "multicam.h"
#include "muxer.h"
#include "gl/session.h"
#include "ui/crew_view.h"
#include "ui/library.h"

namespace gl {
namespace {
constexpr int kFps = 60, kH = 180, kBar = 40, kFrames = 300;  // five seconds
constexpr int kBarsFrom = 240;                                // from the fourth second on the picture is 4:3, between black bars

// A recording with raw pictures (every PC can write and read those). Eight upright bars count the
// frames in twos; a wide one has them twice, red on the left and blue on the right.
bool write_source(const fs::path& file, bool wide, const std::vector<float>& tones) {
  const int w = wide ? 640 : 320;
  AVFormatContext* out = nullptr;
  if (avformat_alloc_output_context2(&out, nullptr, "matroska", narrow(file.wstring()).c_str()) < 0) return false;
  AVStream* v = avformat_new_stream(out, nullptr);
  v->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
  v->codecpar->codec_id = AV_CODEC_ID_RAWVIDEO;
  v->codecpar->codec_tag = MKTAG('I', '4', '2', '0');
  v->codecpar->format = AV_PIX_FMT_YUV420P;
  v->codecpar->width = w;
  v->codecpar->height = kH;
  v->time_base = {1, 1000};
  v->avg_frame_rate = {kFps, 1};
  std::vector<std::unique_ptr<AudioTrackEncoder>> enc;
  std::vector<AVPacket*> sound;
  for (size_t t = 0; t < tones.size(); ++t) {
    enc.push_back(std::make_unique<AudioTrackEncoder>());
    if (!enc.back()->open(160, [&sound, t](AVPacket* p) {
          AVPacket* c = av_packet_clone(p);
          c->stream_index = (int)t + 1;
          sound.push_back(c);
        })) return false;
    AVStream* s = avformat_new_stream(out, nullptr);
    avcodec_parameters_from_context(s->codecpar, enc.back()->ctx());
    s->time_base = {1, 1000};
    av_dict_set(&s->metadata, "title", std::format("Track {}", t + 1).c_str(), 0);
  }
  if (avio_open(&out->pb, narrow(file.wstring()).c_str(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(out, nullptr) < 0) return false;
  std::vector<float> chunk(480 * 2);
  AVPacket* pkt = av_packet_alloc();
  int tens = 0;
  for (int n = 0; n < kFrames; ++n) {
    av_new_packet(pkt, w * kH * 3 / 2);
    uint8_t *y = pkt->data, *u = y + w * kH, *c = u + w * kH / 4;
    const bool barred = !wide && n >= kBarsFrom;
    for (int i = 0; i < kH; ++i)
      for (int x = 0; x < w; ++x) y[i * w + x] = barred ? (x < kBar || x >= w - kBar ? 16 : 130) : (n >> (x % 320 / kBar)) & 1 ? 200 : 60;
    for (int i = 0; i < kH / 2; ++i)
      for (int x = 0; x < w / 2; ++x) {
        u[i * w / 2 + x] = wide && x >= w / 4 ? 190 : 128;
        c[i * w / 2 + x] = wide && x < w / 4 ? 190 : 128;
      }
    pkt->stream_index = 0;
    pkt->pts = pkt->dts = av_rescale(n, 1000, kFps);
    pkt->duration = 1000 / kFps;
    pkt->flags |= AV_PKT_FLAG_KEY;
    if (av_interleaved_write_frame(out, pkt) < 0) return false;
    for (; tens * 10 < (n + 1) * 1000 / kFps; ++tens)
      for (size_t t = 0; t < tones.size(); ++t) {
        for (int k = 0; k < 480; ++k) {
          const bool on = tones[t] > 0 || (tens >= 200 && tens < 210);  // below zero: only for a moment, two seconds in
          chunk[(size_t)k * 2] = chunk[(size_t)k * 2 + 1] = on ? 0.2f * std::sin(6.2831853f * std::abs(tones[t]) * (float)(tens * 480 + k) / kAudioRate) : 0.f;
        }
        enc[t]->write(chunk.data(), 480, (int64_t)tens * 480);
      }
    for (AVPacket* p : sound) {
      av_packet_rescale_ts(p, {1, kAudioRate}, out->streams[p->stream_index]->time_base);
      av_interleaved_write_frame(out, p);
      av_packet_free(&p);
    }
    sound.clear();
  }
  av_packet_free(&pkt);
  const bool ok = av_write_trailer(out) >= 0;
  avio_closep(&out->pb);
  avformat_free_context(out);
  return ok;
}

struct Seen { int number = -1, left = 0, right = 0, u = 0, v = 0; };  // what a picture of the clip shows

// Every picture of a finished clip. Empty: this build can't read that kind.
std::vector<Seen> look_at(const fs::path& file) {
  std::vector<Seen> out;
  AVFormatContext* in = nullptr;
  if (avformat_open_input(&in, narrow(file.wstring()).c_str(), nullptr, nullptr) < 0) return out;
  avformat_find_stream_info(in, nullptr);
  const int vs = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  const AVCodec* c = vs >= 0 ? avcodec_find_decoder(in->streams[vs]->codecpar->codec_id) : nullptr;
  if (c) {
    AVCodecContext* dec = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(dec, in->streams[vs]->codecpar);
    avcodec_open2(dec, c, nullptr);
    AVPacket* pkt = av_packet_alloc();
    AVFrame* f = av_frame_alloc();
    auto take = [&] {
      while (avcodec_receive_frame(dec, f) == 0) {
        Seen s;
        auto luma = [&](double x) { return (int)f->data[0][f->height / 2 * f->linesize[0] + (int)(x * f->width)]; };
        s.number = 0;
        for (int i = 0; i < 8; ++i) if (luma((i + 0.5) / 8) > 130) s.number |= 1 << i;
        s.left = luma(0.02);
        s.right = luma(0.98);
        const int cy = f->height / 4, cx = f->width / 4;
        if (f->format == AV_PIX_FMT_NV12) {
          s.u = f->data[1][cy * f->linesize[1] + cx * 2];
          s.v = f->data[1][cy * f->linesize[1] + cx * 2 + 1];
        } else {
          s.u = f->data[1][cy * f->linesize[1] + cx];
          s.v = f->data[2][cy * f->linesize[2] + cx];
        }
        out.push_back(s);
      }
    };
    while (av_read_frame(in, pkt) >= 0) {
      if (pkt->stream_index == vs && avcodec_send_packet(dec, pkt) == 0) take();
      av_packet_unref(pkt);
    }
    avcodec_send_packet(dec, nullptr);
    take();
    av_packet_free(&pkt);
    av_frame_free(&f);
    avcodec_free_context(&dec);
  }
  avformat_close_input(&in);
  return out;
}

// A grey picture made another size has to stay grey (the fast code in our FFmpeg made it white).
int worst_when_resized() {
  int off = 0;
  for (auto [w, h, to_w, to_h] : {std::array{240, 134, 320, 180}, {1440, 1080, 1280, 720}, {1280, 720, 1920, 1080}, {640, 360, 64, 36}}) {
    std::vector<uint8_t> a((size_t)(w * h * 3 / 2), 130), b((size_t)(to_w * to_h * 3 / 2), 0);
    SwsContext* s = sws_getContext(w, h, AV_PIX_FMT_YUV420P, to_w, to_h, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
    if (!s) return 255;
    const uint8_t* from[4] = {a.data(), a.data() + w * h, a.data() + w * h * 5 / 4, nullptr};
    const int fs[4] = {w, w / 2, w / 2, 0};
    uint8_t* to[4] = {b.data(), b.data() + to_w * to_h, b.data() + to_w * to_h * 5 / 4, nullptr};
    const int ts[4] = {to_w, to_w / 2, to_w / 2, 0};
    sws_scale(s, from, fs, 0, h, to, ts);
    sws_freeContext(s);
    for (uint8_t v : b) off = std::max(off, std::abs(v - 130));
  }
  return off;
}

double strength(const float* p, size_t frames, double hz) {
  double re = 0, im = 0;
  for (size_t i = 0; i < frames; ++i) {
    const double a = 6.283185307 * hz * (double)i / kAudioRate;
    re += p[i * 2] * std::cos(a);
    im += p[i * 2] * std::sin(a);
  }
  return frames ? 2 * std::hypot(re, im) / (double)frames : 0;
}

// How strong a tone is in a stretch of a file's sound track (they're recorded at 0.2).
double tone(const fs::path& file, int track, double hz, int64_t from_ms, int64_t to_ms) {
  TrackReader rd;
  if (!rd.open(file) || track >= rd.tracks()) return -1;
  rd.seek(from_ms);
  std::vector<std::vector<float>> t;
  const size_t n = (size_t)((to_ms - from_ms) * 48);
  rd.read(n, t);
  return strength(t[(size_t)track].data(), n, hz);
}

// A friend's video: the small copy they'd send, out of a recording that changed its shape on the way.
void check_crew_clip(const fs::path& where, const fs::path& root, Session s, const fs::path& mine, const fs::path& theirs, bool h264,
                     const std::function<void(bool, const std::string&, bool)>& check) {
  std::error_code ec;
  const fs::path copy = where / L"copy.mp4";
  const std::vector<SharedTrack> tracks{{0, "Game"}, {1, "Discord"}, {2, "Mic"}};
  if (h264) {
    std::string err;
    const std::atomic<bool> no{false};
    const bool made = make_multicam_copy({{theirs, 0}, {mine, 5200}}, tracks, copy, no, nullptr, &err);
    const auto m = probe(copy);
    const auto spans = m ? spans_from_text(m->comment) : std::vector<PictureSpan>{};
    check(made && m && std::llabs(m->duration_ms - 10'200) < 120 && m->audio_streams == 3,
          std::format("the copy for friends has every part and every sound ({} ms, {} sounds, {}x{}{})", m ? m->duration_ms : 0, m ? m->audio_streams : 0, m ? m->width : 0, m ? m->height : 0, made ? "" : ": " + err), true);
    if (!made || !m) return;
    const auto a = picture_at(spans, 1000, m->width, m->height), b = picture_at(spans, 7000, m->width, m->height);
    check(spans.size() == 2 && std::abs((double)a.w / a.h - 32.0 / 9) < 0.06 && std::abs((double)b.w / b.h - 16.0 / 9) < 0.06,
          std::format("and it knows where the picture is in both ({}x{}, then {}x{})", a.w, a.h, b.w, b.h), true);
    const double first = tone(copy, 0, 500, 1000, 4000), second = tone(copy, 0, 300, 6000, 9000), voice = tone(copy, 2, 1500, 1000, 4000);
    check(std::abs(first - 0.2) < 0.03 && std::abs(second - 0.2) < 0.03 && std::abs(voice - 0.2) < 0.03, std::format("each sound on its own, all the way through ({:.3f}, {:.3f}, {:.3f})", first, second, voice), true);
  } else fs::copy_file(theirs, copy, fs::copy_options::overwrite_existing, ec);

  CrewData d;
  d.ok = d.configured = d.signed_in = true;
  d.me = "me";
  d.name = "Me";
  for (const char* n : {"me", "ana"}) {
    CrewMember m;
    m.username = n;
    d.members.push_back(m);
  }
  CrewVideo v;
  v.id = "selftestclipview";
  v.owner = "ana";
  v.owner_name = "Ana";
  v.session_id = "theirs";
  v.game_id = s.game_id;
  v.match_key = "test-match";
  v.start_utc = "2026-12-24T19:00:01Z";  // she started a second later
  v.kind = "multicam";
  v.duration_ms = h264 ? 10'200 : 5000;
  v.bytes = (int64_t)fs::file_size(copy, ec);
  for (auto& t : tracks) v.tracks.push_back(t.name);
  d.videos.push_back(v);
  const fs::path cached = crew_cache_file(v.id);
  fs::create_directories(cached.parent_path(), ec);
  fs::copy_file(copy, cached, fs::copy_options::overwrite_existing, ec);
  s.extra["match_key"] = v.match_key;
  save_session(root / widen(s.id) / L"session.json", s);
  fs::path original;
  {
    CrewHub hub;
    hub.set_demo(d, {});
    ui::CrewView page;
    ui::LibraryWindow lib;
    lib.create(GetModuleHandleW(nullptr), root.wstring(), L"test");
    lib.set_crew(&hub, &page);
    // Her original of that second. It's another video here, so it can be told apart.
    auto original_comes = [&] {
      CrewVideo o = v;
      o.id = "selftestclipfull";
      o.kind = "full";
      o.range_start_ms = 800;
      o.range_end_ms = o.range_start_ms + 5000;
      o.duration_ms = 5000;
      o.tracks = {"Game", "Discord", "Mic"};
      original = crew_cache_file(o.id);
      fs::copy_file(mine, original, fs::copy_options::overwrite_existing, ec);
      d.videos.push_back(o);
      hub.set_demo(d, {});
    };
    lib.try_crew_clipping(s.id, where / L"clips", h264, original_comes, check);
    DestroyWindow(lib.hwnd());
  }
  // Half a second to two: yours. Then a second of hers without her Discord. Then yours again.
  const fs::path clip = where / L"clips" / L"Both of us.mp4";
  const double g1 = tone(clip, 0, 300, 200, 1300), hers = tone(clip, 0, 500, 1700, 2300), quiet = tone(clip, 0, 900, 1700, 2300), g3 = tone(clip, 0, 300, 2800, 3800);
  check(std::abs(g1 - 0.2) < 0.03 && std::abs(hers - 0.2) < 0.03 && quiet < 0.01 && std::abs(g3 - 0.2) < 0.03,
        std::format("each part sounds like the one you see (yours {:.3f}, hers {:.3f} without Discord {:.3f}, yours {:.3f})", g1, hers, quiet, g3), true);
  const fs::path later = where / L"clips" / L"In full.mp4";
  const double o1 = tone(later, 0, 300, 200, 1300), o2 = tone(later, 0, 300, 1700, 2300), copy_there = tone(later, 0, 500, 1700, 2300), disc = tone(later, 0, 600, 1700, 2300);
  check(std::abs(o1 - 0.2) < 0.03 && std::abs(o2 - 0.2) < 0.03 && copy_there < 0.01 && disc < 0.01,
        std::format("with the original in it, not the small copy, and her sliders as they were ({:.3f}, {:.3f}, {:.3f}, {:.3f})", o1, o2, copy_there, disc), true);
  fs::remove(cached, ec);
  if (!original.empty()) fs::remove(original, ec);
}
}  // namespace

void check_clips(const fs::path& where, bool windows, const std::function<void(bool, const std::string&, bool)>& check) {
  std::error_code ec;
  fs::remove_all(where, ec);
  fs::create_directories(where, ec);
  const int off = worst_when_resized();
  check(off <= 2, std::format("a picture that's made bigger or smaller stays what it was (at most {} off)", off), true);
  const fs::path mine = where / L"mine.mkv", theirs = where / L"theirs.mkv";
  // Game, Discord, mic, rest of the system (yours: only a short beep).
  if (!write_source(mine, false, {300, 600, 1200, -1800}) || !write_source(theirs, true, {500, 900, 1500, 2100})) return check(false, "clip test recordings", true);

  auto sounds = [](float game, float discord, float mic, float rest) {
    return std::vector<RenderPiece::Sound>{{0, ClipSound::Game, game}, {1, ClipSound::Discord, discord}, {2, ClipSound::Mic, mic}, {3, ClipSound::Rest, rest}};
  };
  RenderJob job;
  RenderPiece a, b, c;
  a.file = c.file = mine;
  a.from_ms = 1000; a.to_ms = 2500;
  a.sounds = sounds(1, 0.4f, 1, 0);
  b.file = theirs;
  b.from_ms = 1500; b.to_ms = 2500;
  b.pan = 1;
  b.sounds = sounds(1, 1, 0, 0);
  c.from_ms = 3500; c.to_ms = 4700;
  c.picture = {{0, {0, 0, 320, 180}}, {kBarsFrom * 1000 / kFps, {kBar, 0, 320 - 2 * kBar, kH}}};
  c.sounds = sounds(1, 1, 1, 0);
  job.pieces = {a, b, c};
  job.out.width = 320; job.out.height = 180; job.out.fps = 60;
  job.out.video_kbps = 3000; job.out.audio_kbps = 160;
  constexpr int kWant = (1500 + 1000 + 1200) * kFps / 1000;

  // H.264 if this PC can, or AV1 without a graphics card (which this build can't read back itself).
  std::string err;
  RenderResult res;
  job.dst = where / L"clip \u00e4.mp4";
  bool made = render_clip(job, nullptr, nullptr, &err, &res);
  const bool h264 = made;
  check(made, "a clip in H.264" + (made ? " with " + res.encoder : ": " + err), false);
  if (!made) {
    job.format = ClipFormat::Mp4Av1;
    made = render_clip(job, nullptr, nullptr, &err, &res);
  }
  if (!made) return check(false, "a clip with cuts is made: " + err, true);
  const auto mi = probe(job.dst);
  check(mi && res.frames == kWant && std::llabs(mi->duration_ms - 3700) < 60 && mi->width == 320 && mi->height == 180 && mi->audio_streams == 1,
        std::format("a clip with two cuts is made, to the frame ({} of {} pictures, {} ms, {})", res.frames, kWant, mi ? mi->duration_ms : 0, res.encoder), true);

  if (const auto seen = look_at(job.dst); !seen.empty()) {
    int off = 0, wrong = 0;
    std::string first;
    for (int n = 0; n < (int)seen.size() && n < kWant; ++n) {
      const Seen& s = seen[(size_t)n];
      const int src = n < 90 ? 60 + n : n < 150 ? 90 + n - 90 : 210 + n - 150;
      if (src < kBarsFrom && std::abs(s.number - src) > 1) { ++off; if (first.empty()) first = std::format(" (picture {} shows {} instead of {})", n, s.number, src); }
      if (n >= 95 && n < 145 && (s.u < 170 || s.v > 150)) ++wrong;       // the right side of the wide one: blue
      if (src >= kBarsFrom && (s.left < 100 || s.right < 100)) ++wrong;  // the black bars are gone
    }
    check((int)seen.size() == kWant && off == 0, "every picture is the right one" + first, true);
    check(wrong == 0, std::format("a super wide screen and one with black bars both fill the frame ({} pictures don't)", wrong), true);
  }

  std::string got;
  bool ok = true;
  auto is = [&](double hz, int64_t from, int64_t to, double want) {
    const double v = tone(job.dst, 0, hz, from, to);
    ok &= std::abs(v - want) < 0.02;
    got += std::format(" {:.0f}Hz {:.3f}", hz, v);
  };
  is(300, 200, 1300, 0.2); is(600, 200, 1300, 0.08); is(1200, 200, 1300, 0.2); is(1800, 200, 1300, 0);
  is(500, 1700, 2300, 0.2); is(1500, 1700, 2300, 0); is(300, 1700, 2300, 0);
  is(600, 2700, 3500, 0.2); is(1200, 2700, 3500, 0.2);
  check(ok, "each part has its own sound, as loud as it was set:" + got, true);

  // For editing: the same clip with every sound on a track of its own, as recorded.
  if (h264) {
    RenderJob mkv = job;
    mkv.format = ClipFormat::Mkv;
    mkv.dst = where / L"clip.mkv";
    const bool m = render_clip(mkv, nullptr, nullptr, &err, &res);
    const auto ti = m ? probe(mkv.dst) : std::nullopt;
    check(ti && ti->audio_streams == 5 && std::abs(tone(mkv.dst, 2, 600, 200, 1300) - 0.2) < 0.02 && tone(mkv.dst, 2, 300, 200, 1300) < 0.01,
          "an .mkv has the mix and each sound separately" + (m ? std::string() : ": " + err), true);
  }

  // Into a limit it doesn't fit at first.
  RenderJob small = job;
  small.dst = where / L"small.mp4";
  small.limit_bytes = 200'000;
  small.out.audio_kbps = 64;
  small.out.video_kbps = 2500;
  const bool fits = render_clip(small, nullptr, nullptr, &err, &res);
  check(fits && res.bytes <= small.limit_bytes && fs::file_size(small.dst, ec) == (uintmax_t)res.bytes,
        std::format("a clip is made to fit: {} of {} bytes in {} go(es){}", res.bytes, small.limit_bytes, res.tries, fits ? "" : ": " + err), true);
  RenderJob stopped = job;
  stopped.dst = where / L"stopped.mp4";
  int asked = 0;
  const bool cut_off = !render_clip(stopped, [&] { return ++asked > 30; }, nullptr, &err, &res);
  bool left = false;
  for (auto& f : fs::directory_iterator(where, ec)) left |= f.path().filename().wstring().find(L"stopped") != std::wstring::npos;
  check(cut_off && !left, "a clip that's stopped leaves nothing behind", true);

  // What you hear while editing: the same tracks, with the video's clock, and a slider heard at once.
  // This runs in real time. When this PC was held up in the middle of it (a busy one is), that says nothing about the sound: once more then.
  for (int go = 1;; ++go) {
    SoundPlayer pl;
    pl.open_silently(mine);
    pl.volumes({1, 0, 0, 0});
    pl.follow(1000, false);
    for (int i = 0; i < 300 && pl.waiting(); ++i) Sleep(10);
    std::vector<float> heard, block(480 * 2);
    const int64_t t0 = steady_ms();
    int64_t last = t0, held_up = 0;
    int made_blocks = 0;
    auto play = [&](int64_t until_ms) {
      for (; steady_ms() - t0 < until_ms; Sleep(2)) {
        held_up = std::max(held_up, steady_ms() - last);
        last = steady_ms();
        pl.follow(1000 + steady_ms() - t0, true);
        for (; made_blocks * 10 < steady_ms() - t0; ++made_blocks) {
          pl.render(block.data(), 480);
          heard.insert(heard.end(), block.begin(), block.end());
        }
      }
    };
    play(500);
    pl.volumes({0, 0.5f, 0, 1});
    play(1500);
    // In pieces of 50 ms: the player catches up with the picture by playing a hair faster (0.2% for 5 ms). Nobody hears that, but one
    // long look at exactly one pitch takes it for less sound. Sound that's really missing is still missing.
    auto part = [&](int from_ms, int to_ms, double hz) {
      if (heard.size() < (size_t)to_ms * 96) return -1.0;
      const int step = std::min(50, to_ms - from_ms);
      double sum = 0;
      int n = 0;
      for (int ms = from_ms; ms + step <= to_ms; ms += step, ++n) sum += strength(heard.data() + (size_t)ms * 96, (size_t)step * 48, hz);
      return sum / n;
    };
    const double g1 = part(200, 480, 300), d1 = part(200, 480, 600), g2 = part(600, 950, 300), d2 = part(600, 950, 600);
    // The beep two seconds into the recording: one second after the start, on the video's clock.
    int beep = -1;
    for (int ms = 700; ms < 1400 && beep < 0; ms += 5) if (part(ms, ms + 10, 1800) > 0.1) beep = ms + 5;
    const bool mixed = std::abs(g1 - 0.2) < 0.02 && d1 < 0.01 && g2 < 0.01 && std::abs(d2 - 0.1) < 0.02, in_step = beep > 0 && std::abs(beep - 1000) <= 40;
    pl.close();
    if ((!mixed || !in_step) && held_up > 30 && go < 5) continue;
    check(mixed, std::format("the mixer is heard while it plays (game {:.3f} then {:.3f}, Discord {:.3f} then {:.3f}; go {}, held up {} ms at most)", g1, g2, d1, d2, go, held_up), true);
    check(in_step, std::format("and it stays with the picture (a beep {} ms off)", beep < 0 ? -1 : beep - 1000), true);
    break;
  }

  if (!windows) {
    fs::remove_all(where, ec);
    return;
  }
  // And the clip editor itself, on a recording made of the same pictures and tones.
  const fs::path root = where / L"recordings", folder = root / L"2026-12-24_2000_test";
  fs::create_directories(folder, ec);
  Session s;
  s.id = "2026-12-24_2000_test";
  s.game_id = "test";
  s.game_name = "Test game";
  s.started_utc = "2026-12-24T19:00:00Z";
  s.ended_utc = "2026-12-24T19:00:05Z";
  s.state = SessionState::Complete;
  s.files = {{"recording.mkv", 0, 5000, 320, kH}};
  bool playable = false;
  if (h264) {
    RenderJob whole;
    whole.pieces = {{mine, 0, 5000, 0.5f, false, {}, {{0, ClipSound::Game}, {1, ClipSound::Discord}, {2, ClipSound::Mic}, {3, ClipSound::Rest}}}};
    whole.out = job.out;
    whole.format = ClipFormat::Mkv;
    whole.dst = where / L"whole.mkv";
    playable = render_clip(whole, nullptr, nullptr, &err, &res) && remux_to_mp4(whole.dst, folder / L"recording.mp4", &err);
    if (playable) {
      s.files[0].name = "recording.mp4";
      s.tracks = {{0, "Full mix", "mix"}, {1, "Game", "game"}, {2, "Discord", "discord"}, {3, "Mic", "mic"}, {4, "Rest of system", "system"}};
    }
  }
  if (!playable) {
    fs::copy_file(mine, folder / L"recording.mkv", fs::copy_options::overwrite_existing, ec);
    s.tracks = {{0, "Game", "game"}, {1, "Discord", "discord"}, {2, "Mic", "mic"}, {3, "Rest of system", "system"}};
  }
  s.extra["track_levels"] = std::vector<double>(s.tracks.size(), -20.0);
  if (!save_session(folder / L"session.json", s)) return check(false, "the clip editor's test recording", true);
  {
    ui::LibraryWindow lib;
    lib.create(GetModuleHandleW(nullptr), root.wstring(), L"test");
    lib.try_clipping(s.id, where / L"clips", h264, check);
    const fs::path made_there = where / L"clips" / L"Nice one.mp4";
    // One second in: the game and the mic, and no Discord, because its slider was all the way down.
    const double game = tone(made_there, 0, 300, 500, 2000), disc = tone(made_there, 0, 600, 500, 2000), voice = tone(made_there, 0, 1200, 500, 2000);
    check(std::abs(game - 0.2) < 0.03 && disc < 0.01 && std::abs(voice - 0.2) < 0.03, std::format("and the saved clip sounds like the mixer said (game {:.3f}, Discord {:.3f}, mic {:.3f})", game, disc, voice), true);
    DestroyWindow(lib.hwnd());
  }
  check_crew_clip(where, root, s, mine, theirs, h264, check);
  fs::remove_all(where, ec);
}
}  // namespace gl
