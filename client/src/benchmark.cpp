#include "benchmark.h"
#include "archive.h"
#include <roapi.h>
#include <timeapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <thread>
#include <vector>
#include "clock.h"
#include "d3d.h"
#include "gl/json_safe.h"
#include "gl/log.h"
#include "gl/version.h"
#include "guard.h"
#include "muxer.h"
#include "paths.h"
#include "scaler.h"
#include "video_encoder.h"

namespace gl {
namespace {

double seconds_since(int64_t t0) { return (qpc_100ns() - t0) / 1e7; }

// This program's processor time so far, in seconds over all cores.
double cpu_seconds() {
  FILETIME c, e, k, u;
  if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
  auto t = [](FILETIME f) { return (double)(((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime) / 1e7; };
  return t(k) + t(u);
}

// A stand-in for the game: a detailed picture that pans, with blocks moving over
// it, so the encoder has as much to do as in a real match. Made on the graphics card.
class TestScene {
 public:
  bool create(GpuDevice* gpu, int w, int h) {
    gpu_ = gpu;
    w_ = w;
    h_ = h;
    const int dw = w + kPan, dh = h + kPan;
    std::vector<uint32_t> px((size_t)dw * dh);
    auto noise = [](int x, int y, uint32_t seed) {
      uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
      n = (n ^ (n >> 13)) * 1274126177u;
      return (n ^ (n >> 16)) & 255u;
    };
    for (int y = 0; y < dh; ++y)
      for (int x = 0; x < dw; ++x) {
        // Big shapes, small shapes, edges and a little grain, like a game picture.
        const uint32_t a = noise(x >> 7, y >> 7, 1), b = noise(x >> 4, y >> 4, 2), c = noise(x >> 2, y >> 2, 3), d = noise(x, y, 4);
        const uint32_t v = (a * 9 + b * 4 + c * 2 + d) >> 4;
        const uint32_t r = std::min(255u, v * (128 + (a & 127)) >> 8), g = std::min(255u, v), bl = std::min(255u, v * (255 - (a >> 1)) >> 8);
        px[(size_t)y * dw + x] = 0xFF000000u | r << 16 | g << 8 | bl;
      }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = dw;
    td.Height = dh;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{px.data(), (UINT)dw * 4, 0};
    if (FAILED(gpu->device->CreateTexture2D(&td, &sd, &detail_))) return false;
    td.Width = w;
    td.Height = h;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    return SUCCEEDED(gpu->device->CreateTexture2D(&td, nullptr, &frame_));
  }

  // Draws picture number n and puts it on the canvas the way the recorder does.
  bool draw(int64_t n, VideoEncoder& enc) {
    auto swing = [](int64_t v, int range) { const int64_t p = v % (2 * range); return (UINT)(p < range ? p : 2 * range - p); };
    std::lock_guard lk(gpu_->lock);
    auto* ctx = gpu_->context.Get();
    const UINT ox = swing(n * 6, kPan), oy = swing(n * 2, kPan);
    D3D11_BOX box{ox, oy, 0, ox + (UINT)w_, oy + (UINT)h_, 1};
    ctx->CopySubresourceRegion(frame_.Get(), 0, 0, 0, 0, detail_.Get(), 0, &box);
    const int bw = std::min(180, w_ / 4), bh = std::min(180, h_ / 4);
    for (int i = 0; i < 8; ++i) {
      const UINT dx = swing(n * (5 + i * 3) + i * 211, w_ - bw), dy = swing(n * (3 + i * 2) + i * 137, h_ - bh);
      const UINT sx = (UINT)((i * 397) % (w_ - bw)), sy = (UINT)((i * 263) % (h_ - bh));
      D3D11_BOX b{sx, sy, 0, sx + (UINT)bw, sy + (UINT)bh, 1};
      ctx->CopySubresourceRegion(frame_.Get(), 0, dx, dy, 0, detail_.Get(), 0, &b);
    }
    if (enc.width() == w_ && enc.height() == h_) {
      ctx->CopyResource(enc.canvas(), frame_.Get());
      return true;
    }
    return scaler_.draw(gpu_, frame_.Get(), w_, h_, enc.canvas(), enc.width(), enc.height());
  }

 private:
  static constexpr int kPan = 240;
  GpuDevice* gpu_ = nullptr;
  int w_ = 0, h_ = 0;
  ComPtr<ID3D11Texture2D> detail_, frame_;
  GpuScaler scaler_;
};

// Removes a test file however the test ends.
struct TempFile {
  fs::path path;
  ~TempFile() { std::error_code ec; fs::remove(path, ec); }
};

// How fast the recordings drive really writes, past Windows' own memory.
double disk_speed(const fs::path& dir, double secs, const std::function<bool()>& stop) {
  TempFile f{dir / L"lobbytapes-drive-test.tmp"};
  constexpr DWORD kChunk = 4 << 20;
  HANDLE h = CreateFileW(f.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, nullptr);
  if (h == INVALID_HANDLE_VALUE) return 0;
  auto* buf = static_cast<uint32_t*>(VirtualAlloc(nullptr, kChunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  int64_t bytes = 0;
  const int64_t t0 = qpc_100ns();
  if (buf) {
    uint32_t s = 2463534242u;  // data a drive can't squeeze
    for (DWORD i = 0; i < kChunk / 4; ++i) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; buf[i] = s; }
    while (seconds_since(t0) < secs && bytes < (int64_t)512 << 20 && !stop()) {
      DWORD n = 0;
      if (!WriteFile(h, buf, kChunk, &n, nullptr) || n != kChunk) break;
      bytes += n;
    }
  }
  const double t = seconds_since(t0);
  CloseHandle(h);
  if (buf) VirtualFree(buf, 0, MEM_RELEASE);
  return t > 0 ? bytes / 1e6 / t : 0;
}

void read_pc(BenchResult& r, HMONITOR mon, const BenchOptions& opt, const fs::path& dir) {
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof mi;
  DEVMODEW dm{};
  dm.dmSize = sizeof dm;
  if (GetMonitorInfoW(mon, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
    r.screen_w = (int)dm.dmPelsWidth;
    r.screen_h = (int)dm.dmPelsHeight;
    r.screen_hz = (int)dm.dmDisplayFrequency;
  }
  if (opt.screen_w > 0 && opt.screen_h > 0) { r.screen_w = opt.screen_w; r.screen_h = opt.screen_h; }
  if (r.screen_w < 640 || r.screen_h < 480) { r.screen_w = 1920; r.screen_h = 1080; }
  if (r.screen_h > r.screen_w) std::swap(r.screen_w, r.screen_h);  // an upright monitor: games are still wide
  r.cores = (int)std::max(1u, std::thread::hardware_concurrency());
  MEMORYSTATUSEX ms{};
  ms.dwLength = sizeof ms;
  if (GlobalMemoryStatusEx(&ms)) r.ram_gb = std::round(ms.ullTotalPhys / 1073741824.0 * 10) / 10;
  SYSTEM_POWER_STATUS ps{};
  r.on_battery = GetSystemPowerStatus(&ps) && ps.ACLineStatus == 0;
  ULARGE_INTEGER avail{};
  if (GetDiskFreeSpaceExW(dir.c_str(), &avail, nullptr, nullptr)) r.disk_free_gb = avail.QuadPart / 1e9;
}

VideoSettings settings_for(const BenchStep& s) {
  VideoSettings v;
  v.width = s.width;
  v.height = s.height;
  v.fps = s.fps;
  v.kbps = s.kbps;
  return v;  // H.264, automatic encoder, balanced: what Recommended sets
}

// As many frames as it can in `secs`. Counts what comes out of the encoder, not what goes in.
bool flat_out(GpuDevice& gpu, TestScene& scene, BenchStep& s, double secs, BenchResult& r, const std::function<bool()>& stop) {
  VideoEncoder enc;
  std::string err;
  if (!enc.open(&gpu, settings_for(s), &err)) { r.error = "No working video encoder was found"; log_warn("benchmark: {}", err); return false; }
  r.encoder = enc.name();
  r.hw_encoder = enc.hardware();
  int64_t out = 0, n = 0;
  auto count = [&](AVPacket*) { ++out; };
  // The first frames set the encoder up; they don't count.
  for (; n < 10 && !stop(); ++n) { scene.draw(n, enc); enc.encode(n, count); }
  const int64_t before = out, t0 = qpc_100ns();
  while (seconds_since(t0) < secs && !stop()) {
    if (!scene.draw(n, enc)) { r.error = "The graphics card couldn't draw the test picture"; return false; }
    enc.encode(n, count);
    ++n;
  }
  enc.flush(count);
  const double t = seconds_since(t0);
  s.max_fps = t > 0 ? (out - before) / t : 0;
  return !stop();
}

// A real recording: one frame when it's due, written to the recordings drive.
bool paced(GpuDevice& gpu, TestScene& scene, BenchStep& s, double secs, const fs::path& file, int cores,
           const std::function<bool()>& stop, const std::function<void(double)>& tick) {
  VideoEncoder enc;
  Muxer mux;
  std::string err;
  if (!enc.open(&gpu, settings_for(s), &err) || !mux.open(file, {{enc.ctx(), "Video"}}, &err)) {
    log_warn("benchmark: {}", err);
    return true;  // judged as a bad file
  }
  int64_t sent = 0, saved = 0;  // an encoder that can't keep up drops frames without saying so
  auto write = [&](AVPacket* p) { ++saved; mux.write(0, p, enc.ctx()->time_base); };
  timeBeginPeriod(1);
  constexpr double kWarmUp = 0.5;  // starting up doesn't count as missing frames
  const int64_t t0 = qpc_100ns();
  int64_t last = -1, late = 0, counted = 0;
  double cpu0 = -1, cpu_t0 = 0;
  while (seconds_since(t0) < secs + kWarmUp && !stop()) {
    const int64_t now = qpc_100ns(), pts = (now - t0) * s.fps / 10'000'000;
    if (pts <= last) {
      const int64_t next = t0 + (last + 1) * 10'000'000 / s.fps;
      Sleep((DWORD)std::clamp<int64_t>((next - now) / 10'000, 0, 20));
      continue;
    }
    if (seconds_since(t0) >= kWarmUp) {
      if (cpu0 < 0) { cpu0 = cpu_seconds(); cpu_t0 = seconds_since(t0); }
      else late += pts - last - 1;
      counted += pts - last;
    }
    scene.draw(pts, enc);
    enc.encode(pts, write);
    ++sent;
    if (pts / (s.fps / 5) != last / (s.fps / 5)) tick(seconds_since(t0) / (secs + kWarmUp));
    last = pts;
  }
  const double took = seconds_since(t0);
  if (cpu0 >= 0 && took > cpu_t0) s.cpu_pct = 100.0 * (cpu_seconds() - cpu0) / (took - cpu_t0) / cores;
  timeEndPeriod(1);
  enc.flush(write);
  mux.close();
  if (stop()) return false;
  s.missed_pct = counted > 0 ? std::min(100.0, 100.0 * (late + std::max<int64_t>(0, sent - saved)) / counted) : 100;
  const auto mi = probe(file);
  s.file_ok = mi && mi->width == s.width && mi->height == s.height && std::abs(mi->duration_ms - took * 1000) < 700;
  s.paced = true;
  return true;
}

// Shrinks the test recording the way old matches are shrunk overnight, and checks it plays.
ArchiveStep shrink(const fs::path& src, const std::string& codec, int cq, double secs, const std::function<bool()>& stop,
                   const std::function<void(double)>& tick) {
  ArchiveStep a;
  a.codec = codec;
  TempFile f{src.parent_path() / L"lobbytapes-archive-test.mp4"};
  CompressStats st;
  st.max_s = secs;
  std::string err;
  const int64_t t0 = qpc_100ns();
  const bool ok = compress_video(src, f.path, codec, cq, [&] { tick(std::min(1.0, seconds_since(t0) / secs)); return stop(); }, {}, &err, &st);
  if (stop()) return a;
  if (!ok) {
    log_info("benchmark: archive {}: {}", codec, err);
    return a;
  }
  a.encoder = st.encoder;
  a.hw_encoder = st.hw_encoder;
  a.speed = st.took_s > 0 ? st.video_s / st.took_s : 0;
  const auto in = probe(src), out = probe(f.path);
  a.file_ok = in && out && out->width == in->width && out->height == in->height && std::abs(out->duration_ms - st.video_s * 1000) < 700;
  a.plays = a.file_ok && windows_can_play(f.path);
  return a;
}

BenchResult run(const Config& cfg, HMONITOR mon, const BenchProgress& progress, const std::atomic<bool>* cancel,
                const BenchOptions& opt) {
  RoInitialize(RO_INIT_MULTITHREADED);
  BenchResult r;
  r.when_utc = utc_iso(unix_ms());
  auto stop = [&] { return cancel && cancel->load(); };
  auto say = [&](double done, const std::string& t) { if (progress) progress(std::clamp(done, 0.0, 1.0), t); };
  const int64_t t0 = qpc_100ns();
  say(0.02, "Looking at your PC");

  const fs::path dir = paths::recordings(cfg);
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) { r.error = "The recordings folder can't be used"; return r; }
  read_pc(r, mon, opt, dir);
  if (r.disk_free_gb > 0 && r.disk_free_gb < 1.0) { r.error = "The recordings drive is full"; return r; }

  GpuDevice gpu;
  if (!gpu.create(mon)) { r.error = "No graphics card was found"; return r; }
  r.gpu = gpu.adapter_name;
  r.gpu_software = gpu.vendor_id == 0x1414;
  say(0.06, "Testing your drive");
  r.disk_mb_s = disk_speed(dir, opt.disk_s, stop);
  auto part = [&] { if (opt.on_part) opt.on_part(r); };
  part();
  log_info("benchmark: {} cores, {:.1f} GB memory, screen {}x{} at {} Hz, drive {:.0f} MB/s, {:.0f} GB free{}", r.cores, r.ram_gb,
           r.screen_w, r.screen_h, r.screen_hz, r.disk_mb_s, r.disk_free_gb, r.on_battery ? ", on battery" : "");

  TestScene scene;
  if (!stop() && !scene.create(&gpu, r.screen_w, r.screen_h)) { r.error = "The graphics card couldn't make the test picture"; return r; }

  // From the best quality down, until one passes.
  const auto list = bench_candidates(r.screen_h);
  double at = 0.10;
  TempFile video{dir / L"lobbytapes-video-test.mkv"};
  for (size_t i = 0; i < list.size() && !stop(); ++i) {
    const QualityTemplate& t = *list[i];
    BenchStep s;
    s.template_id = t.id;
    s.fps = t.fps;
    s.kbps = t.kbps;
    recording_size(r.screen_w, r.screen_h, t.max_height, &s.width, &s.height);
    // Most PCs pass on the first or second try, so those get most of the bar.
    const double span = i + 1 < list.size() ? (0.62 - at) * 0.6 : 0.62 - at;
    const std::string what = std::format("Recording {}p at {} fps", s.height, s.fps);
    say(at, what);
    if (!flat_out(gpu, scene, s, opt.flat_out_s, r, stop)) break;
    if (!flat_out_fails(s, r.disk_mb_s)) {
      if (!paced(gpu, scene, s, opt.paced_s, video.path, r.cores, stop,
                 [&](double d) { say(at + span * (0.25 + 0.75 * d), what); })) break;
    }
    const auto v = judge(s, r.disk_mb_s);
    log_info("benchmark: {} {}x{} at {} fps: {} fps flat out{}: {}", t.name, s.width, s.height, s.fps, (int)s.max_fps,
             s.paced ? std::format(", {:.1f}% missed, {:.1f}% processor, file {}", s.missed_pct, s.cpu_pct, s.file_ok ? "ok" : "bad") : "",
             v == BenchVerdict::Pass ? "passed" : "too much");
    r.steps.push_back(s);
    part();
    at += span;
    if (v == BenchVerdict::Pass) break;
  }
  // Old matches: AV1 first, then H.266, which makes the smallest files but is slow. H.265 only if AV1 won't do.
  if (!stop() && !r.steps.empty() && r.steps.back().file_ok) {
    at = 0.62;
    for (const char* codec : {"av1", "vvc", "hevc"}) {
      if (stop()) break;
      if (std::string(codec) == "hevc" && !r.archive.empty() && judge(r.archive[0]) == ArchiveVerdict::Pass) break;
      const std::string what = std::format("Shrinking it to {}", codec_name(codec));
      say(at, what);
      const ArchiveStep a = shrink(video.path, codec, cfg.archive_quality, opt.archive_s, stop, [&](double d) { say(at + 0.15 * d, what); });
      if (stop()) break;
      log_info("benchmark: {} with {}: {:.2f} x real time, file {}, {}", codec_name(codec), a.encoder.empty() ? "nothing" : a.encoder, a.speed,
               a.file_ok ? "ok" : "bad", a.plays ? "plays" : "doesn't play");
      r.archive.push_back(a);
      part();
      at += 0.15;
    }
  }
  r.cancelled = stop();
  decide(r);
  log_info("benchmark: {} in {:.1f} s. {} {}", bench_headline(r), seconds_since(t0), bench_details(r), bench_archive_text(r));
  say(1.0, bench_headline(r));
  return r;
}

fs::path result_file() { return paths::app_data() / L"benchmark.json"; }

}  // namespace

BenchResult run_benchmark(const Config& cfg, HMONITOR mon, const BenchProgress& progress, const std::atomic<bool>* cancel,
                          const BenchOptions& opt) {
  BenchResult failed;
  failed.error = "The test stopped by itself";
  if (!mon) mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
  return guarded("benchmark", [&] { return run(cfg, mon, progress, cancel, opt); }, failed);
}

void save_benchmark(const BenchResult& r) {
  if (r.template_id.empty()) return;
  std::string err;
  if (!atomic_write(result_file(), bench_to_json(r).dump(2), &err)) log_warn("benchmark.json: {}", err);
}

std::optional<BenchResult> load_benchmark() {
  auto t = read_file(result_file());
  return t ? bench_from_json(parse_object(*t)) : std::nullopt;
}

int run_benchmark_cli() {
  std::ofstream out(paths::logs() / L"benchmark.log", std::ios::trunc);
  auto line = [&](const std::string& s) { out << s << std::endl; std::printf("%s\n", s.c_str()); };
  line("Lobby Tapes PC test, " + version_full());
  std::string last;
  const int64_t t0 = qpc_100ns();
  const BenchResult r = run_benchmark(load_config(paths::config_file()), nullptr, [&](double, const std::string& t) {
    if (t != last) line("... " + t);
    last = t;
  });
  line(std::format("PC: {}, {} cores, {:.1f} GB memory, screen {}x{} at {} Hz", r.gpu, r.cores, r.ram_gb, r.screen_w, r.screen_h, r.screen_hz));
  line(std::format("Drive: {:.0f} MB/s, {:.0f} GB free. Encoder: {}{}", r.disk_mb_s, r.disk_free_gb, r.encoder,
                   r.hw_encoder ? " on the graphics card" : ""));
  for (auto& s : r.steps)
    line(std::format("{:8} {}x{} at {} fps: {:.0f} fps flat out{} -> {}", s.template_id, s.width, s.height, s.fps, s.max_fps,
                     s.paced ? std::format(", {:.1f}% missed, {:.1f}% processor, video {}", s.missed_pct, s.cpu_pct, s.file_ok ? "ok" : "BAD")
                             : std::string(", no real-time part"),
                     judge(s, r.disk_mb_s) == BenchVerdict::Pass ? "passed" : "too much"));
  for (auto& a : r.archive)
    if (a.encoder.empty()) line(std::format("archive  {:5} can't be made on this PC", codec_name(a.codec)));
    else line(std::format("archive  {:5} with {}: {:.2f} x real time, video {}, {} -> {}", codec_name(a.codec), a.encoder,
                     a.speed, a.file_ok ? "ok" : "BAD", a.plays ? "plays here" : "doesn't play here",
                     judge(a) == ArchiveVerdict::Pass ? "passed" : "no"));
  line(bench_headline(r));
  line(bench_details(r));
  line(bench_archive_text(r));
  if (!r.template_id.empty())
    line(std::format("Recommended: {}, archive {}, {} GB storage cap, theme \"{}\". Took {:.1f} s.", r.template_id,
                     r.archive_codec.empty() ? "off" : r.archive_codec, r.storage_cap_gb, r.theme, seconds_since(t0)));
  const fs::path dir = paths::recordings(load_config(paths::config_file()));
  std::error_code ec;
  const bool clean = !fs::exists(dir / L"lobbytapes-drive-test.tmp", ec) && !fs::exists(dir / L"lobbytapes-video-test.mkv", ec) &&
                     !fs::exists(dir / L"lobbytapes-archive-test.mp4", ec);
  line(clean ? "Test files removed" : "TEST FILES LEFT BEHIND");
  const bool files_ok = std::all_of(r.steps.begin(), r.steps.end(), [](auto& s) { return !s.paced || s.file_ok; }) &&
                        std::all_of(r.archive.begin(), r.archive.end(), [](auto& a) { return a.encoder.empty() || a.file_ok; });
  return !r.template_id.empty() && clean && files_ok ? 0 : 1;
}

}  // namespace gl
