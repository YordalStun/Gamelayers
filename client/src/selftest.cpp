// `LobbyTapes.exe --selftest`: checks the parts of the recorder that work
// without a game or a GPU, so CI on a plain Windows VM can catch breakage.
#include "selftest.h"
#include "selftest_clip.h"
#include "selftest_packs.h"
#include "selftest_themes.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <mutex>
#include <vector>
#include "audio_capture.h"
#include "audio_encoder.h"
#include "capture_wgc.h"
#include "d3d.h"
#include "scaler.h"
#include "gl/log.h"
#include "gl/match.h"
#include "gl/session.h"
#include "gl/version.h"
#include "hotkeys.h"
#include "archive.h"
#include "matches.h"
#include "muxer.h"
#include "paths.h"
#include "recorder.h"
#include "crew.h"
#include "crew_hub.h"
#include "gl/invite.h"
#include "gl/json_safe.h"
#include "sync.h"
#include "cs2_adapter.h"
#include "http.h"
#include "lan.h"
#include "server_link.h"
#include <nlohmann/json.hpp>
#include "ui/gfx.h"
#include "video_encoder.h"
#include "ui/player.h"

namespace gl {
namespace {
std::string why(const std::string& err) { return err.empty() ? "" : ": " + err; }

struct Report {
  std::ofstream out;
  int failed = 0;
  void line(const std::string& s) {
    out << s << "\n";
    out.flush();
    log_info("selftest: {}", s);
  }
  void check(bool ok, const std::string& what, bool required = true) {
    line(std::string(ok ? "PASS " : required ? "FAIL " : "WARN ") + what);
    if (!ok && required) ++failed;
  }
};

// Writes `seconds` of a 440 Hz tone on track 0 and silence-with-gap on track 1,
// plus video if an encoder works here. Returns true if the MKV was written.
bool write_test_mkv(const fs::path& mkv, Report& rep, bool* had_video) {
  GpuDevice gpu;
  VideoEncoder venc;
  *had_video = false;
  if (gpu.create()) {
    VideoSettings vs;
    vs.width = 640;
    vs.height = 360;
    vs.fps = 30;
    vs.kbps = 2000;
    vs.encoder = "auto";
    std::string err;
    *had_video = venc.open(&gpu, vs, &err);
    rep.check(*had_video, "video encoder on this machine: " + (*had_video ? venc.name() : err), false);
  } else {
    rep.check(false, "Direct3D 11 device", false);
  }

  AudioTrackEncoder a, b;
  Muxer mux;
  const int base = *had_video ? 1 : 0;
  rep.check(a.open(160, [&](AVPacket* p) { mux.write(base, p, {1, kAudioRate}); }), "AAC encoder opens");
  b.open(160, [&](AVPacket* p) { mux.write(base + 1, p, {1, kAudioRate}); });
  std::vector<MuxStream> streams;
  if (*had_video) streams.push_back({venc.ctx(), "Video"});
  streams.push_back({a.ctx(), "Full mix"});
  streams.push_back({b.ctx(), "Mic"});
  std::string err;
  if (!mux.open(mkv, streams, &err)) { rep.check(false, "MKV opens: " + err); return false; }

  const int seconds = 3;
  std::vector<float> chunk(480 * 2);
  for (int i = 0; i < seconds * 100; ++i) {  // 10 ms chunks
    for (int k = 0; k < 480; ++k) {
      float v = 0.2f * std::sin(6.2831853f * 440.f * (i * 480 + k) / kAudioRate);
      chunk[k * 2] = chunk[k * 2 + 1] = v;
    }
    a.write(chunk.data(), 480, (int64_t)i * 480);
    if (i < 100 || i > 200) b.write(chunk.data(), 480, (int64_t)i * 480);  // 1 s gap -> silence
    if (*had_video && i % 3 == 0) {
      venc.encode(i / 3, [&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
    }
  }
  b.pad_to((int64_t)seconds * kAudioRate);
  if (*had_video) venc.flush([&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
  a.flush();
  b.flush();
  mux.close();
  return true;
}

// The GPU scaler: a 400x200 picture, red left and blue right, drawn into 200x100,
// and a wide one into a square (bars top and bottom). Reads the pixels back.
// CS2 Game State Integration: POST two game states to our listener the way CS2
// does and check a headshot kill comes out as a marker.
bool cs2_listener_works(std::string* why) {
  Cs2Adapter ad;
  std::mutex mu;
  std::vector<Marker> got;
  ad.start([] { return int64_t{5000}; }, [&](const Marker& m) { std::lock_guard lk(mu); got.push_back(m); }, {});
  const std::string token = cs2_token();
  auto post = [&](int kills, int hs, const char* rphase = "live") {
    nlohmann::json st = {
        {"provider", {{"appid", 730}, {"steamid", "1"}}},
        {"map", {{"name", "de_mirage"}, {"phase", "live"}, {"round", 1}, {"mode", "competitive"}}},
        {"round", {{"phase", rphase}}},
        {"player", {{"steamid", "1"}, {"team", "CT"}, {"state", {{"round_kills", kills}, {"round_killhs", hs}}},
                    {"match_stats", {{"kills", kills}, {"deaths", 0}, {"assists", 0}, {"mvps", 0}, {"score", 0}}}}},
        {"auth", {{"token", token}}}};
    HttpRequest r;
    r.method = "POST";
    r.host = L"127.0.0.1";
    r.port = cs2::kPort;
    r.path = "/";
    r.body = st.dump();
    r.plain_http = true;
    r.timeout_ms = 2000;
    return http(r).status;
  };
  int status = 0;
  for (int i = 0; i < 20 && (status = post(0, 0)) != 200; ++i) Sleep(100);  // the listener starts on its own thread
  if (status != 200) { *why = std::format("listener didn't answer (HTTP {})", status); ad.stop(); return false; }
  post(1, 1);
  for (int i = 0; i < 20; ++i) {
    { std::lock_guard lk(mu); if (!got.empty()) break; }
    Sleep(50);
  }
  // The next round going live is the moment friends' recordings line up on.
  post(1, 0, "freezetime");
  post(1, 0, "live");
  std::string key;
  for (int i = 0; i < 20 && (key = ad.match_key()).empty(); ++i) Sleep(50);
  ad.stop();
  if (key.rfind("cs2|de_mirage|competitive|r1|", 0) != 0 || !key.ends_with("|5000")) {
    *why = "match key \"" + key + "\"";
    return false;
  }
  std::lock_guard lk(mu);
  if (got.size() != 1 || got[0].label != "Headshot") {
    *why = std::format("{} markers, first \"{}\"", got.size(), got.empty() ? "" : got[0].label);
    return false;
  }
  if (got[0].time_ms != 4750) { *why = std::format("marker at {} ms, wanted 4750", got[0].time_ms); return false; }
  return true;
}

bool scaler_works(std::string* why) {
  GpuDevice gpu;
  if (!gpu.create()) { *why = "no Direct3D 11 device"; return false; }
  auto make = [&](int w, int h, UINT bind, const uint32_t* px, ComPtr<ID3D11Texture2D>& t, D3D11_USAGE use = D3D11_USAGE_DEFAULT) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = use;
    td.BindFlags = bind;
    td.CPUAccessFlags = use == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ : 0;
    D3D11_SUBRESOURCE_DATA sd{px, (UINT)w * 4, 0};
    return SUCCEEDED(gpu.device->CreateTexture2D(&td, px ? &sd : nullptr, &t));
  };
  auto read = [&](ID3D11Texture2D* t, int w, int h, int x, int y) -> uint32_t {
    ComPtr<ID3D11Texture2D> st;
    if (!make(w, h, 0, nullptr, st, D3D11_USAGE_STAGING)) return 0xDEAD;
    gpu.context->CopyResource(st.Get(), t);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(gpu.context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &m))) return 0xDEAD;
    const uint32_t v = reinterpret_cast<const uint32_t*>((const uint8_t*)m.pData + y * m.RowPitch)[x];
    gpu.context->Unmap(st.Get(), 0);
    return v & 0xFFFFFF;
  };
  auto close_to = [](uint32_t got, uint32_t want) {
    for (int sh = 0; sh < 24; sh += 8)
      if (std::abs((int)((got >> sh) & 255) - (int)((want >> sh) & 255)) > 40) return false;
    return true;
  };
  std::vector<uint32_t> px(400 * 200);
  for (int y = 0; y < 200; ++y)
    for (int x = 0; x < 400; ++x) px[y * 400 + x] = x < 200 ? 0xFFFF0000u : 0xFF0000FFu;  // BGRA: red, blue
  ComPtr<ID3D11Texture2D> src, dst, sq;
  if (!make(400, 200, 0, px.data(), src) || !make(200, 100, D3D11_BIND_RENDER_TARGET, nullptr, dst) ||
      !make(200, 200, D3D11_BIND_RENDER_TARGET, nullptr, sq)) { *why = "can't make textures"; return false; }
  GpuScaler sc;
  std::lock_guard lk(gpu.lock);
  if (!sc.draw(&gpu, src.Get(), 400, 200, dst.Get(), 200, 100)) { *why = "the shaders didn't load"; return false; }
  const uint32_t l = read(dst.Get(), 200, 100, 40, 50), r = read(dst.Get(), 200, 100, 160, 50);
  if (!close_to(l, 0xFF0000) || !close_to(r, 0x0000FF)) { *why = std::format("wrong colours {:06x} {:06x}", l, r); return false; }
  if (!sc.draw(&gpu, src.Get(), 400, 200, sq.Get(), 200, 200)) { *why = "second draw failed"; return false; }
  const uint32_t top = read(sq.Get(), 200, 200, 100, 10), mid = read(sq.Get(), 200, 200, 40, 100);
  if (!close_to(top, 0) || !close_to(mid, 0xFF0000)) { *why = std::format("bars wrong {:06x} {:06x}", top, mid); return false; }
  return true;
}

// An HDR screen's picture has to come out the way it looks on a normal one, however bright
// white is set, with highlights still told apart and their colour kept.
bool hdr_works(std::string* why) {
  GpuDevice gpu;
  if (!gpu.create()) { *why = "no Direct3D 11 device"; return false; }
  auto half = [](float f) -> uint16_t {  // positive, ordinary sizes are all we need
    if (f <= 0) return 0;
    int e = 0;
    const float m = std::frexp(f, &e);  // f = m * 2^e, m in 0.5..1
    if (e + 14 <= 0) return 0;
    return (uint16_t)(((e + 14) << 10) | (int)((m * 2 - 1) * 1024));
  };
  auto light = [](float s) { return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); };
  struct Px { float r, g, b; };
  constexpr int N = 10;
  for (const float white : {1.f, 2.5f, 6.f}) {
    // Screen values 0..255 on a normal screen, then white, twice white, four times white, and a bright orange.
    const float s[6] = {0, 16, 64, 128, 200, 220};
    Px in[N];
    for (int i = 0; i < 6; ++i) in[i] = {light(s[i] / 255) * white, light(s[i] / 255) * white, light(s[i] / 255) * white};
    in[6] = {white, white, white};
    in[7] = {2 * white, 2 * white, 2 * white};
    in[8] = {4 * white, 4 * white, 4 * white};
    in[9] = {4 * white, 1 * white, 0};
    std::vector<uint16_t> px(N * 8 * 8 * 4);
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < N * 8; ++x) {
        const Px& p = in[x / 8];
        uint16_t* q = &px[(y * N * 8 + x) * 4];
        q[0] = half(p.r); q[1] = half(p.g); q[2] = half(p.b); q[3] = half(1);
      }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = N * 8; td.Height = 8; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    D3D11_SUBRESOURCE_DATA sd{px.data(), N * 8 * 8, 0};
    ComPtr<ID3D11Texture2D> src, dst, st;
    bool ok = SUCCEEDED(gpu.device->CreateTexture2D(&td, &sd, &src));
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ok = ok && SUCCEEDED(gpu.device->CreateTexture2D(&td, nullptr, &dst));
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ok = ok && SUCCEEDED(gpu.device->CreateTexture2D(&td, nullptr, &st));
    if (!ok) { *why = "can't make textures"; return false; }
    GpuScaler sc;
    std::lock_guard lk(gpu.lock);
    if (!sc.draw(&gpu, src.Get(), N * 8, 8, dst.Get(), N * 8, 8, white)) { *why = "the shaders didn't load"; return false; }
    gpu.context->CopyResource(st.Get(), dst.Get());
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(gpu.context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &m))) { *why = "can't read it back"; return false; }
    int got[N][3];
    for (int i = 0; i < N; ++i) {
      const uint8_t* q = (const uint8_t*)m.pData + 4 * m.RowPitch + (i * 8 + 4) * 4;
      got[i][0] = q[2]; got[i][1] = q[1]; got[i][2] = q[0];
    }
    gpu.context->Unmap(st.Get(), 0);
    for (int i = 0; i < 6; ++i)
      if (std::abs(got[i][1] - (int)s[i]) > 2) { *why = std::format("white at {:.1f}: {:.0f} came out as {}", white, s[i], got[i][1]); return false; }
    if (got[6][1] < 243 || got[7][1] <= got[6][1] || got[8][1] < got[7][1]) { *why = std::format("white at {:.1f}: highlights {} {} {}", white, got[6][1], got[7][1], got[8][1]); return false; }
    // Four parts red to one part green, in light: 255 and 137 as screen values. Cut off, both would be 255: yellow.
    if (got[9][0] < 250 || std::abs(got[9][1] - 137) > 4 || got[9][2] > 2) { *why = std::format("white at {:.1f}: orange came out as {} {} {}", white, got[9][0], got[9][1], got[9][2]); return false; }
  }
  return true;
}

// One track per frequency (0 = silence), plus video when an encoder works: the
// tracks are told apart by their tone, the way the player has to tell them apart.
bool write_tone_mkv(const fs::path& mkv, const std::vector<float>& freqs, int tens_of_ms = 200) {
  GpuDevice gpu;
  VideoEncoder venc;
  bool video = false;
  if (gpu.create()) {
    VideoSettings vs;
    vs.width = 320;
    vs.height = 180;
    vs.fps = 30;
    vs.kbps = 1000;
    vs.encoder = "auto";
    std::string err;
    video = venc.open(&gpu, vs, &err);
  }
  Muxer mux;
  std::vector<std::unique_ptr<AudioTrackEncoder>> enc;
  std::vector<MuxStream> streams;
  if (video) streams.push_back({venc.ctx(), "Video"});
  const int base = video ? 1 : 0;
  for (size_t t = 0; t < freqs.size(); ++t) {
    enc.push_back(std::make_unique<AudioTrackEncoder>());
    const int si = base + (int)t;
    if (!enc.back()->open(160, [&mux, si](AVPacket* p) { mux.write(si, p, {1, kAudioRate}); })) return false;
    streams.push_back({enc.back()->ctx(), "Track " + std::to_string(t + 1)});
  }
  std::string err;
  if (!mux.open(mkv, streams, &err)) return false;
  std::vector<float> chunk(480 * 2);
  for (int i = 0; i < tens_of_ms; ++i) {
    for (size_t t = 0; t < freqs.size(); ++t) {
      for (int k = 0; k < 480; ++k)
        chunk[k * 2] = chunk[k * 2 + 1] =
            freqs[t] > 0 ? (0.1f + 0.25f * (((i / 5) * 7 + (int)t * 3) % 5) / 4.f) * std::sin(6.2831853f * freqs[t] * (i * 480 + k) / kAudioRate) : 0.f;
      enc[t]->write(chunk.data(), 480, (int64_t)i * 480);
    }
    if (video && i % 3 == 0) venc.encode(i / 3, [&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
  }
  if (video) venc.flush([&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
  for (auto& e : enc) e->flush();
  mux.close();
  return true;
}

// How strong a tone is in audio track `track` of a file (0.35 = the test tones at their loudest).
double tone_in(const fs::path& file, int track, double hz) {
  AVFormatContext* in = nullptr;
  if (avformat_open_input(&in, narrow(file.wstring()).c_str(), nullptr, nullptr) < 0) return -1;
  avformat_find_stream_info(in, nullptr);
  int si = -1;
  for (unsigned i = 0; i < in->nb_streams; ++i)
    if (in->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && track-- == 0) si = (int)i;
  double re = 0, im = 0;
  int64_t n = 0;
  if (si >= 0) {
    const AVCodec* c = avcodec_find_decoder(in->streams[si]->codecpar->codec_id);
    AVCodecContext* dec = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(dec, in->streams[si]->codecpar);
    avcodec_open2(dec, c, nullptr);
    AVPacket* pkt = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();
    while (av_read_frame(in, pkt) >= 0) {
      if (pkt->stream_index == si && avcodec_send_packet(dec, pkt) == 0)
        while (avcodec_receive_frame(dec, fr) == 0)
          for (int i = 0; fr->format == AV_SAMPLE_FMT_FLTP && i < fr->nb_samples; ++i, ++n) {
            const double v = reinterpret_cast<float*>(fr->data[0])[i], a = 6.283185307 * hz * (double)n / kAudioRate;
            re += v * std::cos(a);
            im += v * std::sin(a);
          }
      av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
    av_frame_free(&fr);
    avcodec_free_context(&dec);
  }
  avformat_close_input(&in);
  return n ? 2 * std::hypot(re, im) / (double)n : -1;
}

// A whole recording with a different tone on each track: the full mix it ends up with has the
// game, Discord and the mic in it once, and nothing of the rest of the system.
void check_full_mix(const fs::path& where, Report& rep) {
  std::error_code ec;
  fs::remove_all(where, ec);
  const fs::path sdir = where / L"2026-01-02_1200_lol";
  fs::create_directories(sdir, ec);
  const std::vector<float> tones = {2400, 300, 600, 1200, 1800};  // speakers, mic, Discord, game, rest of system
  if (!write_tone_mkv(sdir / L"recording.mkv", tones)) return rep.check(false, "full mix test recording", false);
  Session s;
  s.id = "2026-01-02_1200_lol";
  s.game_id = "lol";
  s.state = SessionState::Recording;
  s.files.push_back({"recording.mkv", 0, 0, 320, 180});
  s.tracks = default_tracks();
  s.tracks.pop_back();  // as recorded before: an .mkv whose first track is the speakers
  save_session(sdir / L"session.json", s);
  recover_sessions(where);
  const auto back = load_session(sdir / L"session.json");
  const fs::path mp4 = sdir / L"recording.mp4";
  std::string got;
  bool ok = back && back->tracks.size() == 6 && back->tracks.back().name == "Everything but your mic" && back->extra.value("mix_no_rest", false);
  for (size_t t = 0; t < tones.size(); ++t) {
    // As strong in the mix as on its own track: a mix that cuts slivers out of the sound loses the high tones first.
    const double v = tone_in(mp4, 0, tones[t]), own = tone_in(mp4, t ? (int)t : 5, tones[t]);
    ok &= t >= 1 && t <= 3 ? own > 0.1 && v > own * 0.93 && v < own * 1.05 : v >= 0 && v < 0.005;
    got += std::format(" {}Hz {:.3f}/{:.3f}", (int)tones[t], v, own);
  }
  rep.check(ok, "the full mix is the game, Discord and the mic, without the rest of the system:" + got);
  bool kept = back.has_value();
  for (int t = 1; t < 5; ++t) kept &= tone_in(mp4, t, tones[(size_t)t]) > 0.1;
  rep.check(kept && tone_in(mp4, 5, 2400) > 0.1, "every sound also keeps its own track, unchanged");
  fs::remove_all(where, ec);
}

// Records like the Recorder does: straight into an .mp4, the full mix made on the way, tones on
// tracks 1 to 5. Halfway the file is copied as a crash would leave it. How long closing took, -1 = failed.
int64_t record_live(const fs::path& mp4, const fs::path& crashed, const std::vector<float>& tones, int seconds) {
  GpuDevice gpu;
  VideoEncoder venc;
  bool video = false;
  if (gpu.create()) {
    VideoSettings vs;
    vs.width = 640;
    vs.height = 360;
    vs.fps = 30;
    vs.kbps = 4000;
    vs.encoder = "auto";
    std::string err;
    video = venc.open(&gpu, vs, &err);
  }
  Muxer mux;
  std::vector<std::unique_ptr<AudioTrackEncoder>> enc;
  std::vector<MuxStream> streams;
  if (video) streams.push_back({venc.ctx(), "Video"});
  const int base = video ? 1 : 0;
  const auto tracks = default_tracks();
  for (size_t t = 0; t < tracks.size(); ++t) {
    enc.push_back(std::make_unique<AudioTrackEncoder>());
    const int si = base + (int)t;
    if (!enc.back()->open(160, [&mux, si](AVPacket* p) { mux.write(si, p, {1, kAudioRate}); })) return -1;
    streams.push_back({enc.back()->ctx(), tracks[t].name});
  }
  LiveMix mix(3, [&](const float* d, int64_t n, int64_t pos) { enc[0]->write(d, n, pos); });
  for (int k = 0; k < 3; ++k) enc[(size_t)k + 1]->set_tap([&mix, k](const float* d, int64_t n) { mix.add(k, d, n); });
  std::string err;
  if (!mux.open(mp4, streams, &err)) return -1;
  std::vector<float> chunk(480 * 2);
  for (int i = 0; i < seconds * 100; ++i) {
    for (size_t t = 1; t < tracks.size(); ++t) {
      for (int k = 0; k < 480; ++k) chunk[k * 2] = chunk[k * 2 + 1] = 0.2f * std::sin(6.2831853f * tones[t] * (float)((i * 480 + k) % kAudioRate) / kAudioRate);
      enc[t]->write(chunk.data(), 480, (int64_t)i * 480);
    }
    const int frame = i * 30 / 100;  // 30 a second; i counts hundredths
    if (video && (i == 0 || frame != (i - 1) * 30 / 100)) venc.encode(frame, [&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
    if (i == seconds * 50) {
      std::error_code ec;
      fs::copy_file(mp4, crashed, fs::copy_options::overwrite_existing, ec);
    }
  }
  const int64_t t0 = steady_ms();
  mix.finish();
  if (video) venc.flush([&](AVPacket* p) { mux.write(0, p, venc.ctx()->time_base); });
  for (auto& e : enc) e->flush();
  return mux.close() ? steady_ms() - t0 : -1;
}

void check_ready_at_once(const fs::path& where, Report& rep) {
  std::error_code ec;
  fs::remove_all(where, ec);
  const fs::path good = where / L"good.mp4", sdir = where / L"recordings" / L"2026-01-03_1200_lol";
  fs::create_directories(sdir, ec);
  const std::vector<float> tones = {0, 300, 600, 1200, 1800, 2400};
  constexpr int kSeconds = 12;
  const int64_t took = record_live(good, sdir / L"recording.mp4", tones, kSeconds);
  auto mi = took >= 0 ? probe(good) : std::nullopt;
  rep.check(mi && mi->audio_streams == 6 && !in_pieces(good) && std::llabs(mi->duration_ms - kSeconds * 1000) < 200,
            std::format("a recording is an ordinary MP4 as soon as it stops ({} ms, {} ms long)", took, mi ? mi->duration_ms : -1));
  auto mix_right = [&](const fs::path& f, std::string* got) {
    bool ok = true;
    for (int t = 1; t <= 5; ++t) {
      const double v = tone_in(f, 0, tones[(size_t)t]), own = tone_in(f, t, tones[(size_t)t]);
      ok &= own > 0.18 && (t <= 3 ? v > own * 0.93 && v < own * 1.05 : v < 0.005);
      *got += std::format(" {}Hz {:.3f}/{:.3f}", (int)tones[(size_t)t], v, own);
    }
    return ok;
  };
  std::string got;
  rep.check(mix_right(good, &got), "the full mix is made while recording:" + got);
  if (ui::media_foundation_ready() && mi && mi->width) {
    double rms = 0, hz = 0;
    std::string order;
    const bool heard = ui::windows_hears(good, 2, &rms, &hz, &order);
    rep.check(heard && std::abs(hz - 600) < 60, std::format("Windows plays it: Discord's track is {} Hz", (int)hz));
  }

  // What a crash leaves behind.
  Session s;
  s.id = "2026-01-03_1200_lol";
  s.game_id = "lol";
  s.state = SessionState::Recording;
  s.files.push_back({"recording.mp4", 0, 0, 640, 360});
  s.tracks = default_tracks();
  s.extra["mix_has_mic"] = s.extra["mix_no_rest"] = true;
  save_session(sdir / L"session.json", s);
  const bool pieces = in_pieces(sdir / L"recording.mp4");
  recover_sessions(where / L"recordings");
  const auto back = load_session(sdir / L"session.json");
  mi = probe(sdir / L"recording.mp4");
  got.clear();
  rep.check(pieces && back && back->state == SessionState::Recovered && mi && mi->audio_streams == 6 && !in_pieces(sdir / L"recording.mp4") &&
                mi->duration_ms > kSeconds * 500 - 2100 && mix_right(sdir / L"recording.mp4", &got),
            std::format("a recording cut off by a crash is repaired ({} of {} ms kept)", mi ? mi->duration_ms : -1, kSeconds * 500));
  fs::remove_all(where, ec);
}

}  // namespace

// A window opens in the middle of the screen, whatever the screen's size and scale, and never larger than the screen.
void check_middle(Report& rep) {
  const RECT a = ui::middle_of({0, 0, 1920, 1040}, 1280, 800), b = ui::middle_of({-2560, 100, 0, 1500}, 1280, 800), c = ui::middle_of({0, 0, 1000, 700}, 1920, 1200);
  rep.check(a.left == 320 && a.top == 120 && a.right == 1600 && a.bottom == 920 && b.left == -1920 && b.top == 400 && c.left == 30 && c.right == 970 && c.top == 21 && c.bottom == 679,
            "windows open in the middle, also on a second or a small screen");
  const HWND h = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  ui::put_in_middle(h, 800, 500);
  RECT r{};
  MONITORINFO mi{sizeof(mi)};
  GetWindowRect(h, &r);
  GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi);
  const int dx = (r.left + r.right) - (mi.rcWork.left + mi.rcWork.right), dy = (r.top + r.bottom) - (mi.rcWork.top + mi.rcWork.bottom);
  rep.check(std::abs(dx) <= 2 && std::abs(dy) <= 2 && r.right - r.left >= 700, std::format("a real window does too ({} x {} at {}, {})", r.right - r.left, r.bottom - r.top, r.left, r.top));
  DestroyWindow(h);
}

// Multicam: two players at once, one a bit behind, catch up and stay together; and they trade places.
// Without sound, so a PC without a sound card can do it too.
void check_multicam(const fs::path& where, Report& rep) {
  std::string err;
  std::error_code ec;
  fs::create_directories(where, ec);
  if (!write_tone_mkv(where / L"a.mkv", {}, 1500) || !remux_to_mp4(where / L"a.mkv", where / L"a.mp4", &err) || !fs::copy_file(where / L"a.mp4", where / L"b.mp4", fs::copy_options::overwrite_existing, ec))
    return rep.check(false, "multicam test videos" + (err.empty() ? "" : ": " + err), false);
  const HWND top = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 640, 240, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  {
    ui::VideoPlayer big, small;
    small.mute(true);
    const bool opened = big.open(top, where / L"a.mp4", 0) && small.open(top, where / L"b.mp4", 0);
    auto run = [&](int ms, const std::function<void()>& each) {
      const DWORD end = GetTickCount() + ms;
      for (MSG m; GetTickCount() < end; Sleep(10)) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (GetTickCount() % 100 < 12) each();
      }
    };
    big.place({0, 0, 320, 180});
    small.place({320, 0, 640, 180});
    if (opened) { big.play(); small.play(); }
    run(2500, [&] { big.tick(); small.tick(); });
    if (!opened || !big.playing() || big.position_ms() < 300) {
      rep.check(false, std::format("multicam: two videos play at once (opened {}, at {} and {} ms)", opened, big.position_ms(), small.position_ms()), false);
    } else {
      small.seek(std::max<int64_t>(0, big.position_ms() - 600));
      const bool can = small.rate(1.1f);
      run(6000, [&] { big.tick(); small.tick(); small.rate(catch_up_rate(small.position_ms() - big.position_ms(), small.rate())); });
      const int64_t apart = std::llabs(small.position_ms() - big.position_ms());
      rep.check(apart < 150, std::format("multicam: the small video caught up ({} ms apart, changing speed {})", apart, can ? "works" : "doesn't work"), can);
      const int64_t was = small.position_ms();
      small.rate(1);
      big.swap(small);
      rep.check(big.file().filename() == L"b.mp4" && small.file().filename() == L"a.mp4" && std::llabs(big.position_ms() - was) < 200 && big.playing(), "multicam: they trade places and play on");
    }
  }
  DestroyWindow(top);
  fs::remove_all(where, ec);
}

// Old matches going to the archive folder, also between drives and when something goes wrong half-way.
void check_moves(const fs::path& where, Report& rep) {
  const fs::path main = where / L"main", arch = where / L"archive", id = L"2026-01-02_2000_lol", dir = main / id;
  std::error_code ec;
  fs::remove_all(where, ec);
  fs::create_directories(dir / L"clips", ec);
  fs::create_directories(arch, ec);
  Session s;
  s.id = "2026-01-02_2000_lol";
  s.state = SessionState::Complete;
  save_session(dir / L"session.json", s);
  const std::string video(300'000, 'v');
  atomic_write(dir / L"recording.mp4", video);
  atomic_write(dir / L"clips" / L"one.mp4", "clip");
  const MatchFolders both{main, arch};
  auto whole = [&](const fs::path& in) {
    const auto v = read_file(in / id / L"recording.mp4"), c = read_file(in / id / L"clips" / L"one.mp4");
    const auto all = match_dirs(both);
    return v && *v == video && c && *c == "clip" && all.size() == 1 && all[0].parent_path() == in;
  };
  auto alone = [&](const fs::path& in) {  // nothing else left lying around
    int n = 0;
    for (auto& e : fs::directory_iterator(in, ec)) (void)e, ++n;
    return n;
  };
  const auto go = [] { return false; };
  std::string err;
  rep.check(!move_match(dir, arch, [] { return true; }, &err, true) && err == "cancelled" && whole(main) && alone(arch) == 0, "a move that's stopped changes nothing" + why(err));
  {
    HANDLE h = CreateFileW((dir / L"recording.mp4").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    err.clear();
    const bool there = move_match(dir, arch, go, &err, true) || move_match(dir, arch, go, &err);
    CloseHandle(h);
    rep.check(!there && whole(main) && alone(arch) == 0, "a match that's being watched stays where it is" + why(err));
  }
  bool ok = move_match(dir, arch, go, &err, true);
  rep.check(ok && whole(arch) && alone(main) == 0 && alone(arch) == 1, "an old match moves to another drive, whole" + why(ok ? "" : err));
  ok = move_match(arch / id, main, go, &err);
  rep.check(ok && whole(main) && alone(arch) == 0, "and within one drive" + why(ok ? "" : err));
  // The power went out: once before the copy got its name, once after.
  fs::rename(dir, main / (L".leaving-" + id.wstring()), ec);
  fs::create_directories(arch / (L".moving-" + id.wstring()), ec);
  finish_moves(main, arch);
  ok = whole(main) && alone(main) == 1 && alone(arch) == 0;
  fs::copy(dir, arch / id, fs::copy_options::recursive, ec);
  fs::rename(dir, main / (L".leaving-" + id.wstring()), ec);
  finish_moves(main, arch);
  rep.check(ok && whole(arch) && alone(main) == 0, "a move broken off by a power cut is put right");
  fs::remove_all(where, ec);
}

int run_selftest(SelftestKind kind) {
  Report rep;
  rep.out.open(paths::logs() / L"selftest.log", std::ios::trunc);
  rep.line("Lobby Tapes self-test, " + version_full());
  rep.line(std::string("FFmpeg libavcodec ") + AV_STRINGIFY(LIBAVCODEC_VERSION_MAJOR) "." +
           AV_STRINGIFY(LIBAVCODEC_VERSION_MINOR) " (" + av_version_info() + ")");

  auto clips = [&](bool windows) {
    check_clips(fs::temp_directory_path() / L"LobbyTapesClips", windows, [&](bool ok, const std::string& what, bool required) { rep.check(ok, what, required); });
  };
  if (kind == SelftestKind::OnlyClips) {
    clips(true);
    rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All required checks passed");
    return rep.failed ? 1 : 0;
  }
  {
    std::string why;
    const bool ok = scaler_works(&why);
    rep.check(ok, "GPU scales 1440p-style frames down to the template size" + (ok ? std::string() : ": " + why), false);
  }
  {
    std::string why;
    const bool ok = hdr_works(&why);
    HdrWatch screen;
    screen.start(GetDesktopWindow());
    rep.check(screen.white() == 0 || screen.white() >= 1, std::format("this PC's screen: {}", screen.white() > 0 ? std::format("HDR, white at {:.0f} nits", screen.white() * 80) : std::string("normal colours")), false);
    screen.stop();
    rep.check(ok, "an HDR screen's picture is recorded in normal colours" + (ok ? std::string() : ": " + why), false);
  }
  {
    std::string why;
    const bool ok = cs2_listener_works(&why);
    rep.check(ok, "CS2 game state turns into a headshot marker and a match key" + (ok ? std::string() : ": " + why));
  }
  check_packs(fs::temp_directory_path() / L"LobbyTapesPacks", [&](bool ok, const std::string& what, bool required) { rep.check(ok, what, required); });
  check_themes(fs::temp_directory_path() / L"LobbyTapesThemes", [&](bool ok, const std::string& what, bool required) { rep.check(ok, what, required); });
  for (const char* e : {"h264_nvenc", "hevc_nvenc", "av1_nvenc", "h264_mf", "hevc_mf", "aac"})
    rep.check(avcodec_find_encoder_by_name(e) != nullptr, std::string("encoder built in: ") + e);
  for (const char* m : {"matroska", "mp4"})
    rep.check(av_guess_format(m, nullptr, nullptr) != nullptr, std::string("muxer built in: ") + m);

  // Record -> MKV -> MP4 -> verify, through the same code the recorder uses.
  const fs::path dir = fs::temp_directory_path() / L"LobbyTapesSelftest";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  bool video = false;
  if (write_test_mkv(dir / L"recording.mkv", rep, &video)) {
    auto mi = probe(dir / L"recording.mkv");
    rep.check(mi && mi->streams == (video ? 3 : 2), "MKV has every track");
    std::string err;
    bool ok = remux_to_mp4(dir / L"recording.mkv", dir / L"recording.mp4", &err);
    rep.check(ok, "MKV converts to MP4" + (ok ? std::string() : ": " + err));
    auto mp = probe(dir / L"recording.mp4");
    rep.check(mp && std::abs(mp->duration_ms - 3000) < 500,
              "MP4 length is 3 s (got " + std::to_string(mp ? mp->duration_ms : -1) + " ms)");
    if (video && ok) {
      std::string cerr;
      bool cut = cut_clip(dir / L"recording.mp4", dir / L"clip.mp4", 1000, 2500, false, &cerr);
      auto ci = cut ? probe(dir / L"clip.mp4") : std::nullopt;
      rep.check(cut && ci && ci->streams == 2, "clip cuts from the MP4 (video + full mix)" + (cerr.empty() ? "" : ": " + cerr));
      // Clip audio choices: tracks mixed into one (the mic folded to mono), or kept separate.
      AudioPlan mixed;
      mixed.mix = {0, 1};
      mixed.mono = {1};
      cerr.clear();
      cut = cut_with_audio(dir / L"recording.mp4", dir / L"clip-mixed.mp4", 1000, 2500, mixed, &cerr);
      ci = cut ? probe(dir / L"clip-mixed.mp4") : std::nullopt;
      rep.check(cut && ci && ci->streams == 2 && ci->audio_streams == 1 && ci->duration_ms > 1000,
                "clip with Full mix + Mic mixed into one track" + (cerr.empty() ? "" : ": " + cerr));
      AudioPlan separate;
      separate.copy = {0, 1};
      cerr.clear();
      cut = cut_with_audio(dir / L"recording.mp4", dir / L"clip-separate.mp4", 1000, 2500, separate, &cerr);
      ci = cut ? probe(dir / L"clip-separate.mp4") : std::nullopt;
      rep.check(cut && ci && ci->audio_streams == 2, "clip with every track kept separate" + (cerr.empty() ? "" : ": " + cerr));
      // Overnight compression needs NVENC: a warning, not a failure, on PCs without it.
      std::string aerr;
      bool comp = compress_video(dir / L"recording.mp4", dir / L"compressed.mp4", "hevc", 30, {}, {}, &aerr);
      auto cm = comp ? probe(dir / L"compressed.mp4") : std::nullopt;
      rep.check(comp && cm && cm->streams == mp->streams && std::abs(cm->duration_ms - mp->duration_ms) < 500,
                "overnight compression (HEVC NVENC)" + (aerr.empty() ? "" : ": " + aerr), false);
    }
  }

  // Crash recovery: a session left in "recording" state with an MKV.
  {
    const fs::path sdir = dir / L"recordings" / L"2026-01-01_1200_lol";
    fs::create_directories(sdir, ec);
    bool v = false;
    write_test_mkv(sdir / L"recording.mkv", rep, &v);
    Session s;
    s.id = "2026-01-01_1200_lol";
    s.game_id = "lol";
    s.game_name = "League of Legends";
    s.state = SessionState::Recording;
    s.files.push_back({"recording.mkv", 0, 0, 640, 360});
    s.tracks = {{0, "Full mix", "mix"}, {1, "Mic", "mic"}};
    s.add_marker({"m_0001", 1500, MarkerSource::Manual, "Marked", "high"});
    save_session(sdir / L"session.json", s);
    recover_sessions(dir / L"recordings");
    auto back = load_session(sdir / L"session.json");
    rep.check(back && back->state == SessionState::Recovered, "interrupted session is recovered");
    rep.check(back && !back->files.empty() && back->files[0].name == "recording.mp4" && fs::exists(sdir / L"recording.mp4"),
              "recovered session has an MP4");
    rep.check(back && back->highlights.size() == 1, "recovered session has its highlight");
    {
      auto mi = probe(sdir / L"recording.mp4");
      rep.check(back && back->extra.value("mix_has_mic", false) && back->tracks.size() == 3 && mi && mi->audio_streams == 3 &&
                    back->tracks.back().name == "Without your mic",
                "your mic is mixed into the Full mix (" + std::to_string(mi ? mi->audio_streams : 0) + " audio tracks)");
      const nlohmann::json lv = back && back->extra.contains("track_levels") ? back->extra["track_levels"] : nlohmann::json::array();
      std::string l;
      for (auto& x : lv) l += (l.empty() ? "" : ", ") + std::to_string((int)x.get<double>()) + " dB";
      rep.check(lv.size() == 3 && lv[0].get<double>() > -40 && lv[1].get<double>() > -40,
                "track levels measured, Full mix and Mic have sound (" + l + ")");
    }
    if (v)
      rep.check(back && fs::exists(sdir / L"thumb.jpg") && back->extra.contains("thumbs") &&
                    back->extra["thumbs"].size() >= 2,
                "Library pictures made from the video (" +
                    std::to_string(back && back->extra.contains("thumbs") ? back->extra["thumbs"].size() : 0) + " frames)");
  }

  check_full_mix(fs::temp_directory_path() / L"LobbyTapesFullMix", rep);
  check_ready_at_once(fs::temp_directory_path() / L"LobbyTapesReady", rep);
  clips(kind == SelftestKind::Everything);

  rep.check(parse_hotkey("Ctrl+Alt+M").has_value() && !parse_hotkey("Ctrl+Banana").has_value(), "hotkey parsing");
  HICON ic = ui::make_tray_icon(ui::TrayState::Recording, 32);
  rep.check(ic != nullptr, "Direct2D draws the tray icon");
  if (ic) DestroyIcon(ic);

  check_moves(fs::temp_directory_path() / L"LobbyTapesMoves", rep);

  // Machine capabilities: informative only (CI has no GPU, sound card or display session).
  rep.check(WindowCapture::supported(), "Windows.Graphics.Capture available", false);
  rep.check(process_loopback_supported(), "per-app audio capture available (Windows 10 2004+)", false);

  // The built-in player picks audio tracks by their place in the file: a silent
  // Full mix and swapped Mic / Game tracks came from trusting Windows' numbering.
  if (ui::media_foundation_ready()) {
    const std::vector<float> tones = {0, 300, 1200, 600, 2400};
    const fs::path tdir = fs::temp_directory_path() / L"LobbyTapesTones";
    fs::create_directories(tdir, ec);
    std::string terr;
    if (write_tone_mkv(tdir / L"tones.mkv", tones) && remux_to_mp4(tdir / L"tones.mkv", tdir / L"tones.mp4", &terr)) {
      bool all = true, read_any = false;
      std::string order, got;
      for (int k = 0; k < (int)tones.size(); ++k) {
        double rms = 0, hz = 0;
        if (!ui::windows_hears(tdir / L"tones.mp4", k, &rms, &hz, &order)) { all = false; got += " ?"; continue; }
        read_any = true;
        const bool right = tones[k] == 0 ? rms < 0.01 : (rms > 0.05 && std::abs(hz - tones[k]) < tones[k] * 0.1);
        all &= right;
        got += std::format(" {}={}", k + 1, tones[k] == 0 ? std::string(rms < 0.01 ? "silent" : "NOT silent") : std::to_string((int)hz) + "Hz");
      }
      rep.line("Windows stream order for the audio tracks: " + order);
      if (read_any) rep.check(all, "player plays each audio track by its place in the file:" + got);
      else rep.check(false, "Media Foundation reads the test file", false);
    } else {
      rep.check(false, "audio track test file" + (terr.empty() ? "" : ": " + terr), false);
    }
    fs::remove_all(tdir, ec);
    check_middle(rep);
    check_multicam(fs::temp_directory_path() / L"LobbyTapesMulticam", rep);
  } else {
    rep.check(false, "Media Foundation available", false);
  }

  fs::remove_all(dir, ec);
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All required checks passed");
  return rep.failed ? 1 : 0;
}

}  // namespace gl

// `LobbyTapes.exe --server-test <owner's setup line>`:
// a whole crew, for real, against a running server with nobody in it yet. This PC
// becomes the owner, then a friend, then the owner again, through the same code
// the Crew pages use (WinHTTP, certificates in Windows, DPAPI, the sync worker).
namespace gl {
namespace {
bool wait_for(const std::function<bool()>& f, int seconds) {
  for (int i = 0; i < seconds * 10; ++i) {
    if (f()) return true;
    Sleep(100);
  }
  return false;
}
}  // namespace

int run_server_test(const std::string& setup_line) {
  Report rep;
  rep.out.open(paths::logs() / L"server-test.log", std::ios::trunc);
  rep.line("Lobby Tapes server test, " + version_full());
  if (load_server_state().configured) {
    rep.check(false, "this PC is already in a crew, and the test would replace that. Run it on another PC");
    return 1;
  }
  std::string err, reason;
  const fs::path root = fs::temp_directory_path() / L"LobbyTapesServerTest";
  std::error_code ec;
  fs::remove_all(root, ec);
  auto reply_ok = [](const ServerApi::Reply& r) { return r.status >= 200 && r.status < 300; };

  // ---- the owner sets up the crew
  const auto setup = parse_invite(setup_line, &err);
  rep.check(setup.has_value(), "setup line reads" + why(err));
  if (!setup) return 1;
  JoinInfo info;
  {
    Invite wrong = *setup;  // someone in between, pretending to be the server
    wrong.tag[0] = wrong.tag[0] == 'A' ? 'B' : 'A';
    std::string e;
    rep.check(!JoinDoor(wrong).lookup(&info, &e), "a server that isn't the one in the line is refused: " + e);
  }
  bool ok = JoinDoor(*setup).lookup(&info, &err);
  rep.check(ok && info.kind == "setup", "server answers the setup line" + why(err));
  ok = JoinDoor(*setup).join({"sam", "Sam \u00e9", "a-good-password", "Test crew"}, &reason, &err);
  rep.check(ok, "becomes the owner" + why(err));
  if (!ok) return 1;

  ServerState st = load_server_state();
  refresh_server_state(st);
  rep.check(st.reachable, "server reachable with this PC's certificate" + why(st.error));
  rep.check(st.reachable && !st.mismatch, "client and server on the same build (" + std::to_string(st.server_build) + ")");
  CrewData crew = fetch_crew();
  rep.check(crew.ok && crew.is_admin && crew.group == "Test crew" && crew.name == "Sam \u00e9" && !crew.invite.empty(), "Crew page loads for the owner" + why(crew.error));
  const std::string crew_line = crew.invite;

  ServerApi api;
  rep.check(api.open(&err) && api.has_credentials(), "sign-in is remembered" + why(err));
  rep.check(api.change_password("a-good-password", "a-new-password-1", &err), "changes password" + why(err));
  for (const char* page : {"overview", "users", "storage", "settings", "encoding", "log"}) {
    auto r = api.call("GET", std::string("/admin/") + page);
    rep.check(r.status == 200, std::string("Admin page answers: ") + page + (r.status == 200 ? "" : " (" + reply_error(r) + ")"));
  }
  auto set = api.call("POST", "/admin/settings", R"({"max_members":6})");
  rep.check(reply_ok(set) && jint(parse_object(set.body), "max_members") == 6, "Admin changes a setting");

  // Resumable upload in chunks, and back again.
  std::string data(2'500'000, '\0');
  for (size_t i = 0; i < data.size(); ++i) data[i] = (char)(i * 131 + 7);
  nlohmann::json b = {{"kind", "multicam"}, {"bytes", (int64_t)data.size()}, {"session_id", "selftest"}, {"game_id", "lol"}};
  auto c = api.call("POST", "/api/uploads", b.dump());
  rep.check(c.status == 201, "upload created (HTTP " + std::to_string(c.status) + " " + reply_error(c) + ")");
  const std::string id = jstr(parse_object(c.body), "id");
  int64_t off = 0;
  size_t told = 0;
  for (int i = 0; i < 5 && !id.empty() && off < (int64_t)data.size(); ++i) {
    auto r = api.call("PUT", "/api/uploads/" + id + "?offset=" + std::to_string(off), data.substr((size_t)off, 1'000'000), "application/octet-stream", 30000,
                      [&](size_t sent) { told = sent; return true; });
    if (r.status != 200) break;
    off = jint(parse_object(r.body), "offset");
  }
  rep.check(off == (int64_t)data.size() && told == 500'000, "upload completes in chunks and reports progress (" + std::to_string(off) + " bytes)");
  crew = fetch_crew();
  const CrewVideo* mine = crew.video(id);
  rep.check(mine != nullptr, "the uploaded copy is listed for the crew");
  if (mine) {
    fs::remove(crew_cache_file(id), ec);
    uint64_t seen = 0;
    const bool dl = download_crew_video(*mine, nullptr, [&](uint64_t done, uint64_t) { seen = done; }, &err);
    auto got = read_file(crew_cache_file(id));
    rep.check(dl && got && *got == data && seen == data.size(), "streamed download matches what was sent" + (dl ? "" : why(err)));
    fs::remove(crew_cache_file(id), ec);
  }
  auto pc = api.call("POST", "/api/new-pc", "{}");
  const std::string own_line = jstr(parse_object(pc.body), "line");
  rep.check(!own_line.empty(), "makes a line for another PC");

  // ---- a match on this PC, for the friend to ask about
  const fs::path dir = root / L"2026-01-02_2000_lol";
  fs::create_directories(dir, ec);
  bool video = false;
  const bool have = write_test_mkv(dir / L"recording.mkv", rep, &video) && remux_to_mp4(dir / L"recording.mkv", dir / L"recording.mp4", &err);
  rep.check(have, "a recording to share" + (have ? "" : why(err)));
  Session s;
  s.id = "2026-01-02_2000_lol";
  s.game_id = "lol";
  s.game_name = "League of Legends";
  s.started_utc = utc_iso(unix_ms() - 3'600'000);
  s.state = SessionState::Complete;
  s.files.push_back({"recording.mp4", 0, 3000, 640, 360});
  s.tracks = {{0, "Full mix", "mix"}, {1, "Mic", "mic"}};
  s.extra["multicam"] = {{"status", "skipped"}};
  s.extra["clips"] = nlohmann::json::array({{{"label", "Test clip"}, {"file", "recording.mp4"}, {"start_ms", 0}, {"end_ms", 3000}}});
  save_session(dir / L"session.json", s);

  // Sharing a clip and being online, through the worker the app runs.
  {
    TransferBoard board;
    SyncWorker worker;
    worker.start(nullptr, {root}, &board);
    const auto clips = local_clips({root});
    rep.check(clips.size() == 1, "saved clips are found");
    if (!clips.empty()) {
      const auto item = to_outbox(clips[0]);
      add_to_outbox(item);
      worker.wake();
      const bool sent = wait_for([&] { auto t = board.find(item.key); return t && t->state >= Transfer::Done; }, 40);
      auto t = board.find(item.key);
      rep.check(sent && t->state == Transfer::Done && load_outbox().empty(), "a shared clip is sent" + (t ? why(t->note) : ""));
      crew = fetch_crew();
      rep.check(std::any_of(crew.videos.begin(), crew.videos.end(), [](auto& v) { return v.kind == "clip" && v.title == "Test clip"; }), "the crew sees the clip");
    }
    worker.set_presence("in_game", "lol", "League of Legends", "test-match");
    rep.check(wait_for([&] {
      crew = fetch_crew();
      return !crew.members.empty() && crew.members[0].state == "in_game" && crew.members[0].game == "League of Legends";
    }, 15), "the crew sees what you're playing");
    worker.stop();
    crew = fetch_crew();
    rep.check(!crew.members.empty() && crew.members[0].state == "offline", "and that you've closed the app");
  }

  // ---- a friend joins with the invite
  leave_server();
  rep.check(!load_server_state().configured && !fetch_crew().configured, "leaving forgets the server");
  const auto invite = parse_invite(crew_line, &err);
  ok = invite && JoinDoor(*invite).lookup(&info, &err);
  rep.check(ok && info.kind == "crew" && info.crew == "Test crew" && info.members.size() == 1 && info.members[0] == "Sam \u00e9", "the invite shows the crew and who's in it" + why(err));
  if (!invite) return 1;
  reason.clear();
  rep.check(!JoinDoor(*invite).join({"sam", "Someone", "another-password", ""}, &reason, &err) && reason == "username_taken", "a taken user name is refused: " + err);
  err.clear();
  ok = JoinDoor(*invite).join({"bo", "Big Bo", "another-password", ""}, &reason, &err);
  rep.check(ok, "a friend joins with a name of their own" + why(err));
  crew = fetch_crew();
  rep.check(crew.ok && !crew.is_admin && crew.invite.empty() && crew.members.size() == 2 && crew.name_of("bo") == "Big Bo" && crew.name_of("sam") == "Sam \u00e9",
            "friends see each other's names, and no admin things" + why(crew.error));
  {
    ServerApi friend_api;
    friend_api.open(nullptr);
    rep.check(friend_api.call("GET", "/admin/overview").status == 403, "Admin is closed to friends");
  }
  ClipAsk ask;
  ask.owner = "sam";
  ask.session_id = s.id;
  ask.game_id = s.game_id;
  ask.game = s.game_name;
  ask.start_utc = s.started_utc;
  ask.range_start_ms = 500;
  ask.range_end_ms = 2500;
  err.clear();
  rep.check(ask_for_clip(ask, &err), "a friend asks for a stretch of a match" + why(err));
  ClipAsk words;
  words.owner = "sam";
  words.note = "that thing you did";
  rep.check(ask_for_clip(words, &err), "and for a clip in their own words" + why(err));

  // ---- the owner, on a new PC, says yes
  leave_server();
  const auto dev = parse_invite(own_line, &err);
  ok = dev && JoinDoor(*dev).lookup(&info, &err);
  rep.check(ok && info.kind == "device" && info.username == "sam", "the new-PC line knows whose it is" + why(err));
  JoinForm back;
  back.password = "a-new-password-1";
  err.clear();
  rep.check(dev && JoinDoor(*dev).join(back, &reason, &err), "the owner is back on a new PC" + why(err));
  crew = fetch_crew();
  rep.check(crew.ok && crew.is_admin && crew.requests.size() == 2 && crew.requests[0].needs_me() && crew.requests[0].requester_name == "Big Bo", "both requests are waiting" + why(crew.error));
  ServerApi owner;
  owner.open(nullptr);
  int64_t range = 0;
  for (auto& r : crew.requests) {
    if (r.kind == "range") range = r.id;
    const bool yes = r.kind == "range";
    rep.check(reply_ok(owner.call("POST", std::format("/api/requests/{}/decision", r.id), yes ? R"({"approve":true})" : R"({"approve":false})")), yes ? "says yes to one" : "and no to the other");
  }
  auto request = [&] {
    crew = fetch_crew();
    for (auto& r : crew.requests) if (r.id == range) return r;
    return CrewRequest{};
  };
  {
    TransferBoard board;
    SyncWorker worker;
    worker.start(nullptr, {root}, &board);
    const std::string key = "req:" + std::to_string(range);
    const bool ended = wait_for([&] { auto t = board.find(key); return t && t->state >= Transfer::Done; }, 60);
    auto t = board.find(key);
    if (video) {
      rep.check(ended && t->state == Transfer::Done, "it's cut from the recording and sent" + (t ? why(t->note) : ""));
      const auto r = request();
      const CrewVideo* v = crew.video(r.upload_id);
      rep.check(r.status == "approved" && v && v->kind == "full" && v->bytes > 0, "the friend has it (" + r.status + ")");
      if (v && download_crew_video(*v, nullptr, nullptr, &err)) {
        auto mi = probe(crew_cache_file(v->id));
        rep.check(mi && mi->streams == 3 && mi->duration_ms >= 1500 && mi->duration_ms <= 3200, "and it plays, with every sound track (" + std::to_string(mi ? mi->duration_ms : -1) + " ms)");
        fs::remove(crew_cache_file(v->id), ec);
      } else {
        rep.check(false, "the sent clip downloads" + why(err));
      }
    } else {
      rep.check(ended, "no video encoder here, so the request is answered as unavailable (" + request().status + ")", false);
    }
    worker.stop();
  }

  // ---- LAN Mode: the original goes over by itself, also during a game, and nothing here removes it first
  {
    rep.check(reply_ok(owner.call("POST", "/admin/settings", R"({"lan_mode":true})")), "LAN Mode is switched on");
    const auto found = ask_lan(owner.crew_tag(), {owner.port()});
    rep.check(!found.empty(), "the server is found on this network" + (found.empty() ? std::string() : " (" + found[0].host + ")"));
    rep.check(ask_lan(std::string(16, 'A'), {owner.port()}, 600).empty(), "and only answers its own crew");
    const fs::path before = root / L"2026-01-01_2000_lol";  // recorded before it was switched on
    fs::create_directories(before, ec);
    Session old = s;
    old.id = "2026-01-01_2000_lol";
    old.started_utc = utc_iso(unix_ms() - 7'200'000);
    save_session(before / L"session.json", old);
    const fs::path party = root / L"2026-01-03_2000_lol";
    fs::create_directories(party, ec);
    std::string film(9'000'000, '\0');
    for (size_t i = 0; i < film.size(); ++i) film[i] = (char)(i * 37 + 5);
    std::ofstream(party / L"recording.mp4", std::ios::binary) << film;
    std::ofstream(party / L"recording-2.mp4", std::ios::binary) << film.substr(0, 1'000'000);
    Session now = s;
    now.id = "2026-01-03_2000_lol";
    now.started_utc = utc_iso(unix_ms() + 60'000);
    now.files = {{"recording.mp4", 0, 3000, 640, 360}, {"recording-2.mp4", 3000, 1000, 640, 360}};
    now.extra = {{"match_key", "test-match"}, {"multicam", {{"status", "skipped"}}}, {"stats", {{"kills", 7}, {"deaths", 2}, {"assists", 9}}}};
    Marker m;
    m.id = "t1";
    m.time_ms = 1500;
    m.label = "Double kill";
    m.weight = "high";
    now.add_marker(m);
    save_session(party / L"session.json", now);

    TransferBoard board;
    SyncWorker worker;
    worker.set_presence("in_game", "lol", "League of Legends", "test-match");
    worker.start(nullptr, {root}, &board);
    const bool sent = wait_for([&] { auto t = board.find("lan:" + now.id); return t && t->state >= Transfer::Done; }, 60);
    auto t = board.find("lan:" + now.id);
    rep.check(sent && t->state == Transfer::Done, "a recording made in LAN Mode is sent whole, during a game" + (t ? why(t->note) : ""));
    crew = fetch_crew();
    std::vector<const CrewVideo*> parts;
    for (auto& v : crew.videos) if (v.kind == "game") parts.push_back(&v);
    rep.check(parts.size() == 2 && parts[0]->lan && parts[0]->until_utc.empty() && parts[0]->session_id == now.id, std::format("both its files are there and stay, and nothing older ({})", parts.size()));
    for (auto* v : parts) if (v->range_start_ms == 0 && download_crew_video(*v, nullptr, nullptr, &err)) {
      const auto got = read_file(crew_cache_file(v->id));
      rep.check(got && *got == film, "and it's the same to the last bit");
      fs::remove(crew_cache_file(v->id), ec);
    }
    const auto told = wait_for([&] {
      const auto after = load_session(party / L"session.json");
      return after && jstr(after->extra, "played").size() > 0 && after->extra.contains("lan") && jstr(after->extra["lan"], "status") == "uploaded";
    }, 15);
    const auto pj = parse_object(owner.call("GET", std::format("/api/played?from={}&to={}", unix_ms() - 600'000, unix_ms() + 600'000)).body);
    bool seen = false;
    for (auto& p : jlist(pj, "played")) seen |= jstr(p, "session_id") == now.id && jlist(p, "moments").size() == 1 && jint(p["score"], "kills") == 7;
    rep.check(told && seen, "the crew knows who played, with score and moments");
    const auto lan = parse_object(owner.call("GET", "/admin/lan").body);
    rep.check(jbool(lan, "on") && jint(lan, "games") == 2 && !jlist(lan, "people").empty(), "the Admin page counts them");
    nlohmann::json here;
    for (auto& p : jlist(lan, "people")) if (jbool(p, "found")) here = p;
    rep.check(jint(here, "mbps") > 0 && jstr(here, "over") == "same" && worker.lan().party > 0,
              std::format("and shows how this PC is connected ({}, {} Mbit/s)", jstr(here, "over"), jint(here, "mbps")));
    worker.stop();
    owner.call("POST", "/admin/settings", R"({"lan_mode":false})");
    set_lan_route({});
  }

  leave_server();
  fs::remove_all(root, ec);
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All server checks passed");
  return rep.failed ? 1 : 0;
}

// `LobbyTapes.exe --server-test-file <file.gl-cert> <one-time password>`: the older
// way in, with a setup file made on the server.
int run_setup_file_test(const std::wstring& setup_file, const std::string& temp_pw) {
  Report rep;
  rep.out.open(paths::logs() / L"server-test.log", std::ios::trunc);
  rep.line("Lobby Tapes setup file test, " + version_full());
  if (load_server_state().configured) {
    rep.check(false, "this PC is already in a crew, and the test would replace that. Run it on another PC");
    return 1;
  }
  std::string err;
  rep.check(import_setup_file(setup_file, &err), "setup file imports" + why(err));
  CrewData crew = fetch_crew();
  rep.check(crew.configured && !crew.signed_in, "and asks to sign in");
  ServerApi api;
  rep.check(api.open(&err), "certificate opens" + why(err));
  bool must = false;
  const bool ok = api.login(api.username(), temp_pw, &must, &err);
  rep.check(ok && must, "one-time password signs in and has to be changed" + (ok ? "" : why(err)));
  crew = fetch_crew();
  rep.check(crew.signed_in && crew.must_change_password, "the Crew page asks for a new password");
  rep.check(api.change_password(temp_pw, "a-third-password", &err), "and takes it" + why(err));
  crew = fetch_crew();
  rep.check(crew.ok && crew.members.size() >= 1, "then shows the crew" + why(crew.error));
  leave_server();
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All setup file checks passed");
  return rep.failed ? 1 : 0;
}
}  // namespace gl
