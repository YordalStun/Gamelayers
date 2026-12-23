// `LobbyTapes.exe --selftest`: checks the parts of the recorder that work
// without a game or a GPU, so CI on a plain Windows VM can catch breakage.
#include "selftest.h"
#include <windows.h>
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
#include "gl/session.h"
#include "gl/version.h"
#include "hotkeys.h"
#include "archive.h"
#include "muxer.h"
#include "paths.h"
#include "recorder.h"
#include "crew.h"
#include "cs2_adapter.h"
#include "http.h"
#include "server_link.h"
#include <nlohmann/json.hpp>
#include "ui/gfx.h"
#include "video_encoder.h"
#include "ui/player.h"

namespace gl {
namespace {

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

// One track per frequency (0 = silence), plus video when an encoder works: the
// tracks are told apart by their tone, the way the player has to tell them apart.
bool write_tone_mkv(const fs::path& mkv, const std::vector<float>& freqs) {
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
  for (int i = 0; i < 200; ++i) {  // 2 s in 10 ms chunks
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

}  // namespace

int run_selftest() {
  Report rep;
  rep.out.open(paths::logs() / L"selftest.log", std::ios::trunc);
  rep.line("Lobby Tapes self-test, " + version_full());
  rep.line(std::string("FFmpeg libavcodec ") + AV_STRINGIFY(LIBAVCODEC_VERSION_MAJOR) "." +
           AV_STRINGIFY(LIBAVCODEC_VERSION_MINOR) " (" + av_version_info() + ")");

  {
    std::string why;
    const bool ok = scaler_works(&why);
    rep.check(ok, "GPU scales 1440p-style frames down to the template size" + (ok ? std::string() : ": " + why), false);
  }
  {
    std::string why;
    const bool ok = cs2_listener_works(&why);
    rep.check(ok, "CS2 game state turns into a headshot marker and a match key" + (ok ? std::string() : ": " + why));
  }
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

  rep.check(parse_hotkey("Ctrl+Alt+M").has_value() && !parse_hotkey("Ctrl+Banana").has_value(), "hotkey parsing");
  HICON ic = ui::make_tray_icon(ui::TrayState::Recording, 32);
  rep.check(ic != nullptr, "Direct2D draws the tray icon");
  if (ic) DestroyIcon(ic);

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
  } else {
    rep.check(false, "Media Foundation available", false);
  }

  fs::remove_all(dir, ec);
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All required checks passed");
  return rep.failed ? 1 : 0;
}

}  // namespace gl

// `LobbyTapes.exe --server-test <file.gl-cert> <temporary password>`: the real
// sign-in and upload path (WinHTTP, this PC's certificate) against a running server.
namespace gl {
int run_server_test(const std::wstring& setup, const std::string& temp_pw) {
  Report rep;
  rep.out.open(paths::logs() / L"server-test.log", std::ios::trunc);
  rep.line("Lobby Tapes server test, " + version_full());
  std::string err;
  rep.check(import_setup_file(setup, &err), "setup file imports" + (err.empty() ? "" : ": " + err));
  ServerState st = load_server_state();
  refresh_server_state(st);
  rep.check(st.reachable, "server reachable with this PC's certificate" + (st.error.empty() ? "" : ": " + st.error));
  rep.check(st.reachable && !st.mismatch, "client and server on the same build (" + std::to_string(st.server_build) + ")");

  ServerApi api;
  rep.check(api.open(&err), "certificate opens" + (err.empty() ? "" : ": " + err));
  bool must = false;
  bool in = api.login(api.username(), temp_pw, &must, &err);
  rep.check(in, "signs in with the temporary password" + (in ? "" : ": " + err));
  rep.check(must, "server asks for a new password");
  rep.check(api.change_password(temp_pw, "a-new-password-1", &err), "changes password" + (err.empty() ? "" : ": " + err));
  {
    ServerApi again;  // a fresh start signs in from the saved (DPAPI) password
    again.open(nullptr);
    auto r = again.call("GET", "/api/me");
    rep.check(r.status == 200, "saved sign-in works after a restart (HTTP " + std::to_string(r.status) + ")");
  }
  auto p = api.call("POST", "/api/presence", R"({"state":"in_game","game_id":"lol","match_key":"test"})");
  rep.check(p.status == 200, "presence accepted");

  // Resumable upload in three chunks.
  std::string data(2'500'000, '\0');
  for (size_t i = 0; i < data.size(); ++i) data[i] = (char)(i * 131 + 7);
  nlohmann::json b = {{"kind", "multicam"}, {"bytes", (int64_t)data.size()}, {"session_id", "selftest"}, {"game_id", "lol"}};
  auto c = api.call("POST", "/api/uploads", b.dump());
  rep.check(c.status == 201, "upload created (HTTP " + std::to_string(c.status) + " " + reply_error(c) + ")");
  std::string id = c.status == 201 ? nlohmann::json::parse(c.body).value("id", "") : "";
  int64_t off = 0;
  const int64_t chunk = 1'000'000;
  for (int i = 0; i < 5 && !id.empty() && off < (int64_t)data.size(); ++i) {
    auto r = api.call("PUT", "/api/uploads/" + id + "?offset=" + std::to_string(off), data.substr((size_t)off, (size_t)chunk),
                      "application/octet-stream");
    if (r.status != 200) break;
    off = nlohmann::json::parse(r.body).value("offset", off);
  }
  rep.check(off == (int64_t)data.size(), "upload completes in chunks (" + std::to_string(off) + " bytes)");
  auto s = id.empty() ? ServerApi::Reply{} : api.call("GET", "/api/uploads/" + id);
  rep.check(s.status == 200 && s.body.find("\"ready\"") != std::string::npos, "server marks the copy ready");
  auto m = id.empty() ? ServerApi::Reply{} : api.call("GET", "/api/uploads/" + id + "/media");
  rep.check(m.status == 200 && m.body == data, "downloaded copy matches what was sent");

  // The Crew page: group, members, friends' videos (our own copy shows up too), and the
  // streaming download that friends' views use.
  CrewData crew = fetch_crew();
  rep.check(crew.ok, "Crew page loads" + (crew.error.empty() ? "" : ": " + crew.error));
  const CrewVideo* mine = nullptr;
  for (auto& v : crew.videos) if (v.id == id) mine = &v;
  rep.check(mine != nullptr, "the uploaded copy is listed for the group");
  if (mine) {
    std::error_code ec;
    fs::remove(crew_cache_file(mine->id), ec);
    bool dl = download_crew_video(*mine, nullptr, nullptr, &err);
    auto got = read_file(crew_cache_file(mine->id));
    rep.check(dl && got && *got == data, "streamed download to the cache matches" + (dl ? "" : ": " + err));
    fs::remove(crew_cache_file(mine->id), ec);
  }
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All server checks passed");
  return rep.failed ? 1 : 0;
}
}  // namespace gl
