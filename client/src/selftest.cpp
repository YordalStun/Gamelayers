// `GameLayers.exe --selftest`: checks the parts of the recorder that work
// without a game or a GPU, so CI on a plain Windows VM can catch breakage.
#include "selftest.h"
#include <windows.h>
#include <cmath>
#include <fstream>
#include <vector>
#include "audio_capture.h"
#include "audio_encoder.h"
#include "capture_wgc.h"
#include "d3d.h"
#include "gl/log.h"
#include "gl/session.h"
#include "gl/version.h"
#include "hotkeys.h"
#include "muxer.h"
#include "paths.h"
#include "recorder.h"
#include "ui/gfx.h"
#include "video_encoder.h"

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

}  // namespace

int run_selftest() {
  Report rep;
  rep.out.open(paths::logs() / L"selftest.log", std::ios::trunc);
  rep.line("Game Layers self-test, " + version_full());
  rep.line(std::string("FFmpeg libavcodec ") + AV_STRINGIFY(LIBAVCODEC_VERSION_MAJOR) "." +
           AV_STRINGIFY(LIBAVCODEC_VERSION_MINOR) " (" + av_version_info() + ")");

  for (const char* e : {"h264_nvenc", "hevc_nvenc", "av1_nvenc", "h264_mf", "hevc_mf", "aac"})
    rep.check(avcodec_find_encoder_by_name(e) != nullptr, std::string("encoder built in: ") + e);
  for (const char* m : {"matroska", "mp4"})
    rep.check(av_guess_format(m, nullptr, nullptr) != nullptr, std::string("muxer built in: ") + m);

  // Record -> MKV -> MP4 -> verify, through the same code the recorder uses.
  const fs::path dir = fs::temp_directory_path() / L"GameLayersSelftest";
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
    s.add_marker({"m_0001", 1500, MarkerSource::Manual, "Marked", "high"});
    save_session(sdir / L"session.json", s);
    recover_sessions(dir / L"recordings");
    auto back = load_session(sdir / L"session.json");
    rep.check(back && back->state == SessionState::Recovered, "interrupted session is recovered");
    rep.check(back && !back->files.empty() && back->files[0].name == "recording.mp4" && fs::exists(sdir / L"recording.mp4"),
              "recovered session has an MP4");
    rep.check(back && back->highlights.size() == 1, "recovered session has its highlight");
  }

  rep.check(parse_hotkey("Ctrl+Alt+M").has_value() && !parse_hotkey("Ctrl+Banana").has_value(), "hotkey parsing");
  HICON ic = ui::make_tray_icon(ui::TrayState::Recording, 32);
  rep.check(ic != nullptr, "Direct2D draws the tray icon");
  if (ic) DestroyIcon(ic);

  // Machine capabilities: informative only (CI has no GPU, sound card or display session).
  rep.check(WindowCapture::supported(), "Windows.Graphics.Capture available", false);
  rep.check(process_loopback_supported(), "per-app audio capture available (Windows 10 2004+)", false);

  fs::remove_all(dir, ec);
  rep.line(rep.failed ? std::to_string(rep.failed) + " check(s) failed" : "All required checks passed");
  return rep.failed ? 1 : 0;
}

}  // namespace gl
