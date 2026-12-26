#include "encoder.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include "gl/log.h"
#include "gl/schedule.h"
#include "proc.h"
#include "sysinfo.h"

namespace gl::server {
using nlohmann::json;

namespace {
constexpr double kPixels720 = 1280.0 * 720.0;
double as_double(const json& j, const char* k) {
  auto it = j.find(k);
  if (it == j.end()) return 0;
  if (it->is_number()) return it->get<double>();
  try { return it->is_string() ? std::stod(it->get<std::string>()) : 0; } catch (...) { return 0; }
}
double ratio(const std::string& s) {  // "60000/1001"
  try {
    auto slash = s.find('/');
    const double a = std::stod(s), b = slash == std::string::npos ? 1 : std::stod(s.substr(slash + 1));
    return b > 0 ? a / b : 0;
  } catch (...) { return 0; }
}
std::string last_line(const std::string& s) {
  auto nl = s.find_last_of('\n');
  return nl == std::string::npos ? s : s.substr(nl + 1);
}
}  // namespace

// ---------------------------------------------------------------- tools

Tools::Tools() : ffmpeg_(find_program("ffmpeg")), ffprobe_(find_program("ffprobe")) {}

std::optional<MediaInfo> Tools::probe(const fs::path& file) const {
  if (!ready()) return std::nullopt;
  auto r = run_program({ffprobe_.string(), "-v", "error", "-show_format", "-show_streams", "-of", "json", file.string()});
  auto j = json::parse(r.out, nullptr, false);
  if (r.code != 0 || j.is_discarded() || !j.is_object() || !j.contains("streams")) return std::nullopt;
  MediaInfo m;
  for (auto& s : j["streams"]) {
    const std::string type = s.value("codec_type", "");
    if (type == "audio") ++m.audio_tracks;
    if (type != "video" || !m.codec.empty()) continue;
    m.codec = s.value("codec_name", "");
    m.width = s.value("width", 0);
    m.height = s.value("height", 0);
    m.fps = ratio(s.value("avg_frame_rate", "0/1"));
    m.seconds = as_double(s, "duration");
  }
  if (j.contains("format") && m.seconds <= 0) m.seconds = as_double(j["format"], "duration");
  if (m.codec.empty() || m.width <= 0 || m.height <= 0 || m.seconds <= 0) return std::nullopt;
  return m;
}

std::string Tools::audio_checksums(const fs::path& file) const {
  auto r = run_program({ffmpeg_.string(), "-v", "error", "-nostdin", "-i", file.string(), "-map", "0:a?", "-c", "copy", "-f", "streamhash", "-hash", "sha256", "-"},
                       10 * 60'000);
  // Lines are "<stream number>,a,SHA256=...": the numbers differ when the video moves, the order doesn't.
  std::string out;
  if (r.code != 0) return "error: " + last_line(r.err);
  for (size_t a = 0; a < r.out.size();) {
    size_t b = std::min(r.out.find('\n', a), r.out.size());
    std::string l = r.out.substr(a, b - a);
    if (auto eq = l.find('='); eq != std::string::npos) out += l.substr(eq + 1) + "\n";
    a = b + 1;
  }
  return out;
}

std::vector<std::string> Tools::encoders_for(const std::string& codec) const {
  std::lock_guard lk(mu_);
  if (encoders_.empty() && ready()) encoders_ = run_program({ffmpeg_.string(), "-hide_banner", "-encoders"}).out;
  static const std::map<std::string, std::vector<std::string>> all = {
      {"h264", {"libx264", "h264_nvenc", "h264_mf"}}, {"hevc", {"libx265", "hevc_nvenc", "hevc_mf"}}, {"av1", {"libsvtav1", "av1_nvenc"}}};
  std::vector<std::string> out;
  if (auto it = all.find(codec); it != all.end())
    for (auto& e : it->second)
      if (encoders_.find(" " + e + " ") != std::string::npos) out.push_back(e);
  return out;
}

std::vector<std::string> Tools::command(const fs::path& in, const fs::path& out, const MediaInfo& src, const EncodeTarget& t,
                                        const std::string& enc) const {
  std::vector<std::string> a{ffmpeg_.string(), "-hide_banner", "-v", "error", "-nostdin", "-y", "-progress", "pipe:1"};
  auto add = [&](std::initializer_list<std::string> x) { a.insert(a.end(), x); };
#ifdef _WIN32
  // The one that comes with us draws rubbish with its fast code for resizing pictures; without it it's right, and quicker.
  if (std::error_code ec; fs::equivalent(ffmpeg_.parent_path(), program_dir(), ec)) add({"-cpuflags", "0"});
#endif
  add({"-i", in.string(), "-map", "0:v:0", "-map", "0:a?", "-map_metadata", "0", "-c:a", "copy"});
  int h = src.height;
  std::string vf;
  if (t.height && t.height < src.height) { vf = std::format("scale=-2:{}", t.height); h = t.height; }
  double fps = src.fps;
  if (t.fps && src.fps > t.fps + 0.5) { vf += (vf.empty() ? "" : ",") + std::format("fps={}", t.fps); fps = t.fps; }
  if (!vf.empty()) add({"-vf", vf});
  add({"-c:v", enc, "-pix_fmt", enc.ends_with("_nvenc") || enc.ends_with("_mf") ? "nv12" : "yuv420p"});
  const int q = t.quality == "small" ? 0 : t.quality == "high" ? 2 : 1;
  auto rate = [&](int small, int mid, int high) { return std::to_string(q == 0 ? small : q == 2 ? high : mid); };
  // Fixed-rate encoders without a quality mode get a bitrate that suits the picture.
  const double bits = (t.codec == "h264" ? 0.075 : 0.05) * (q == 0 ? 0.7 : q == 2 ? 1.5 : 1.0);
  const int kbps = t.kbps ? t.kbps : std::max(400, static_cast<int>(static_cast<double>(src.width) * h / src.height * h * std::max(24.0, fps) * bits / 1000));
  const std::string br = std::to_string(kbps) + "k";
  if (enc == "libx264") { add({"-preset", "veryfast"}); if (t.kbps) add({"-b:v", br}); else add({"-crf", rate(30, 26, 22)}); }
  else if (enc == "libx265") { add({"-preset", "veryfast", "-x265-params", "log-level=error"}); if (t.kbps) add({"-b:v", br}); else add({"-crf", rate(32, 28, 24)}); }
  else if (enc == "libsvtav1") { add({"-preset", "9"}); if (t.kbps) add({"-b:v", br}); else add({"-crf", rate(42, 36, 30)}); }
  else if (enc.ends_with("_nvenc")) { add({"-preset", "p5"}); if (t.kbps) add({"-b:v", br}); else add({"-rc", "vbr", "-cq", rate(34, 30, 25), "-b:v", "0"}); }
  else add({"-b:v", br});
  if (t.codec == "hevc") add({"-tag:v", "hvc1"});  // the tag Windows and Apple players look for
  add({"-g", std::to_string(std::max(48, static_cast<int>(std::lround(std::max(24.0, fps) * 4))))});  // a clean seek point every 4 s
  add({"-movflags", "+faststart", "-f", "mp4", out.string()});
  return a;
}

// ---------------------------------------------------------------- the worker

Encoder::Encoder(EncodeHost host, fs::path work) : host_(std::move(host)), work_(std::move(work)) {
  auto read = [&](const char* key) {
    auto t = host_.load(key);
    auto j = json::parse(t.value_or("{}"), nullptr, false);
    return j.is_object() ? j : json::object();
  };
  test_ = read("encode_test");
  const json l = read("encode_speed");
  for (auto& [k, v] : l.items()) if (v.is_number()) learned_[k] = v.get<double>();
}

void Encoder::start() {
  if (run_.exchange(true)) return;
  std::error_code ec;
  fs::remove_all(work_, ec);  // left over from a power cut
  fs::create_directories(work_, ec);
  th_ = std::thread([this] {
    while (run_) {
      try { loop(); } catch (const std::exception& e) {
        log_error("encoding: {}", e.what());
        std::unique_lock lk(mu_);
        cv_.wait_for(lk, std::chrono::seconds(30), [this] { return !run_; });
      }
    }
  });
}
void Encoder::stop() {
  if (!run_.exchange(false)) return;
  cancel_ = true;
  { std::lock_guard lk(mu_); woken_ = true; }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}
void Encoder::wake() {
  { std::lock_guard lk(mu_); woken_ = true; }
  cv_.notify_all();
}
void Encoder::run_now() { now_ = true; cancel_ = false; wake(); }
void Encoder::stop_job() { now_ = false; cancel_ = true; wake(); }
bool Encoder::start_test(std::string* err) {
  if (!tools_.ready()) { if (err) *err = "ffmpeg isn't on this server, so it can't make videos smaller"; return false; }
  if (testing_) { if (err) *err = "the speed test is already running"; return false; }
  want_test_ = true;
  wake();
  return true;
}
void Encoder::say(const std::string& s) {
  std::lock_guard lk(mu_);
  state_text_ = s;
}

int64_t Encoder::window_left_ms(const RunSettings& s) const {
  if (now_) return 24 * 3600'000LL;
  if (!s.encode_on) return 0;
  const int now = minutes_of_day(unix_ms(), s.utc_offset_min);
  if (!in_window(now, s.encode_start, s.encode_end)) return 0;
  if (s.encode_start == s.encode_end) return 24 * 3600'000LL;
  return static_cast<int64_t>((s.encode_end - now + 1440) % 1440) * 60'000LL;
}

double Encoder::speed(const EncodeTarget& t) const {
  std::lock_guard lk(mu_);
  double x = 0;
  if (auto it = learned_.find(t.codec); it != learned_.end()) x = it->second;
  else if (test_.contains("codecs") && test_["codecs"].contains(t.codec)) x = as_double(test_["codecs"][t.codec], "speed");
  const double h = t.height ? t.height : 720;
  return x * kPixels720 / (h * h * 16 / 9);
}
void Encoder::learn_speed(const EncodeTarget& t, double x) {
  json j = json::object();
  {
    std::lock_guard lk(mu_);
    const double h = t.height ? t.height : 720;
    const double at720 = x * (h * h * 16 / 9) / kPixels720;
    double& v = learned_[t.codec];
    v = v > 0 ? v * 0.6 + at720 * 0.4 : at720;
    for (auto& [k, s] : learned_) j[k] = s;
  }
  host_.save("encode_speed", j.dump());
}

std::string Encoder::encoder_for(const std::string& codec) const {
  {
    std::lock_guard lk(mu_);
    if (test_.contains("codecs") && test_["codecs"].contains(codec))
      if (auto e = test_["codecs"][codec].value("encoder", std::string{}); !e.empty()) return e;  // the one that worked in the test
  }
  auto all = tools_.encoders_for(codec);
  return all.empty() ? std::string{} : all.front();
}

std::optional<EncodeHost::Job> Encoder::next_job(const RunSettings& s, int64_t left) {
  const double x = speed(s.target);
  const int64_t whole = s.encode_start == s.encode_end ? 24 * 3600'000LL : static_cast<int64_t>((s.encode_end - s.encode_start + 1440) % 1440) * 60'000LL;
  for (auto& j : host_.waiting()) {
    if (x > 0 && j.seconds > 0) {
      const auto need = static_cast<int64_t>(j.seconds / x * 1.1 * 1000);
      if (!now_ && need > whole) { host_.mark(j.id, "skipped", "too long to finish in the quiet hours"); continue; }
      if (need > left) continue;  // a shorter one may still fit tonight
    }
    return j;
  }
  return std::nullopt;
}

void Encoder::loop() {
  {
    std::unique_lock lk(mu_);
    cv_.wait_for(lk, std::chrono::seconds(15), [this] { return woken_ || !run_; });
    woken_ = false;
  }
  if (!run_) return;
  if (want_test_.exchange(false)) run_test();
  const RunSettings s = host_.settings();
  if (!tools_.ready()) return say("ffmpeg isn't on this server, so it can't make videos smaller");
  if (!s.encode_on && !now_) return say("Off");
  const int64_t left = window_left_ms(s);
  if (left <= 0) return say(std::format("Waits until {:02}:{:02}", s.encode_start / 60, s.encode_start % 60));
  if (auto why = host_.hold(); !why.empty()) return say("Waiting: " + why);
  if (encoder_for(s.target.codec).empty()) return say("this server's ffmpeg can't make " + s.target.label());
  auto job = next_job(s, left);
  if (!job) {
    now_ = false;
    return say(host_.waiting().empty() ? "Nothing left to do" : "The rest won't fit before the quiet hours end");
  }
  cancel_ = false;
  encode(*job, s.target);
  wake();  // straight on to the next
}

void Encoder::encode(const EncodeHost::Job& job, const EncodeTarget& t) {
  say("Looking at " + job.name);
  auto src = tools_.probe(job.file);
  if (!src) return host_.mark(job.id, "failed", "this file couldn't be read");
  auto rank = [](const std::string& c) { return c == "av1" || c == "vvc" ? 3 : c == "hevc" ? 2 : 1; };
  const bool shrinks = (t.height && t.height < src->height) || (t.fps && src->fps > t.fps + 0.5);
  if (!shrinks && (rank(src->codec) > rank(t.codec) || (src->codec == t.codec && t.codec != "h264")))
    return host_.mark(job.id, "skipped", "already small");

  const std::string enc = encoder_for(t.codec);
  const fs::path out = work_ / (job.id + ".mp4");
  std::error_code ec;
  fs::remove(out, ec);
  { std::lock_guard lk(mu_); current_ = job.name; progress_ = 0; }
  struct Clear { Encoder* e; ~Clear() { std::lock_guard lk(e->mu_); e->current_.clear(); e->progress_ = 0; } } clear{this};
  std::string err;
  auto p = Proc::start(tools_.command(job.file, out, *src, t, enc), [&](const std::string& l) {
    if (l.rfind("out_time_us=", 0) != 0) return;
    try {
      const double done = std::stod(l.substr(12)) / 1e6 / src->seconds;
      std::lock_guard lk(mu_);
      progress_ = std::clamp(done, 0.0, 1.0);
    } catch (...) {}
  }, &err);
  if (!p) { host_.mark(job.id, "failed", "ffmpeg didn't start: " + err); return; }
  log_info("encoding {} ({}, {:.0f} min) to {} with {}", job.id, format_bytes(static_cast<uint64_t>(job.bytes)), src->seconds / 60, t.label(), enc);
  int64_t worked = 0, last = steady_ms(), quiet_since = 0;
  std::string stopped;
  while (!p->wait(300)) {
    const int64_t now = steady_ms();
    if (!p->paused()) worked += now - last;
    last = now;
    if (!run_ || cancel_) { stopped = "stopped"; break; }
    if (window_left_ms(host_.settings()) <= 0) { stopped = "the quiet hours ended"; break; }
    if (!host_.still_there(job.id)) { stopped = "deleted"; break; }
    const std::string why = host_.hold();
    if (!why.empty()) {
      quiet_since = 0;
      p->pause(true);
      say("Paused: " + why);
    } else if (p->paused()) {
      if (!quiet_since) quiet_since = now;
      if (now - quiet_since > 5000) p->pause(false);  // wait a moment, a friend may send the next part
    } else say("Making it smaller");
  }
  double done;
  { std::lock_guard lk(mu_); done = progress_; }
  if (!stopped.empty()) {
    p.reset();
    fs::remove(out, ec);
    if (done > 0.05 && worked > 5000) learn_speed(t, src->seconds * done / (static_cast<double>(worked) / 1000));
    log_info("encoding {} stopped at {:.0f}%: {}", job.id, done * 100, stopped);
    return;  // still in the queue
  }
  const int code = p->exit_code();
  err = last_line(p->errors());
  p.reset();
  auto give_up = [&](const std::string& state, const std::string& note) {
    fs::remove(out, ec);
    log_warn("encoding {}: {}", job.id, note);
    host_.mark(job.id, state, note);
  };
  if (code != 0) return give_up("failed", err.empty() ? "ffmpeg stopped with an error" : err);
  if (worked > 1000) learn_speed(t, src->seconds / (static_cast<double>(worked) / 1000));

  // Check before anything is replaced.
  say("Checking " + job.name);
  auto made = tools_.probe(out);
  if (!made) return give_up("failed", "the smaller file couldn't be read");
  if (made->audio_tracks != src->audio_tracks || std::abs(made->seconds - src->seconds) > 1.0)
    return give_up("failed", "the smaller file didn't match the original");
  if (src->audio_tracks && tools_.audio_checksums(job.file) != tools_.audio_checksums(out))
    return give_up("failed", "the sound didn't match the original exactly");
  const auto bytes = static_cast<int64_t>(fs::file_size(out, ec));
  if (bytes <= 0 || bytes > job.bytes * 95 / 100) return give_up("skipped", "already small");
  for (int i = 0; i < 120 && run_; ++i) {  // someone may be watching the original
    if (!host_.still_there(job.id)) break;
    if (host_.replace(job.id, out, bytes, t.label())) {
      log_info("encoded {}: {} -> {}", job.id, format_bytes(static_cast<uint64_t>(job.bytes)), format_bytes(static_cast<uint64_t>(bytes)));
      return;
    }
    say("Waiting: a friend is watching " + job.name);
    std::unique_lock lk(mu_);
    cv_.wait_for(lk, std::chrono::seconds(5), [this] { return !run_; });
  }
  fs::remove(out, ec);
}

// Times a few seconds of moving picture with each codec, so the owner sees
// what this machine manages before choosing.
json Encoder::run_test() {
  testing_ = true;
  struct Done { std::atomic<bool>& t; ~Done() { t = false; } } done{testing_};
  say("Measuring how fast this server is");
  json res = {{"tested_utc", utc_iso(unix_ms())}, {"codecs", json::object()}};
  std::error_code ec;
  fs::create_directories(work_, ec);
  const fs::path raw = work_ / "speed-test.yuv", out = work_ / "speed-test.mp4";
  constexpr int W = 1280, H = 720, N = 24, LOOPS = 4, FPS = 60;
  {
    std::ofstream f(raw, std::ios::binary | std::ios::trunc);
    std::string y(static_cast<size_t>(W) * H, '\0'), uv(static_cast<size_t>(W) * H / 2, '\x80');
    uint32_t rnd = 1;
    for (int n = 0; n < N; ++n) {
      for (int r = 0; r < H; ++r)
        for (int c = 0; c < W; ++c) {
          const int block = (((c + n * 9) / 48) * 37 + ((r + n * 4) / 48) * 71) & 127;
          rnd = rnd * 1664525u + 1013904223u;
          y[static_cast<size_t>(r) * W + static_cast<size_t>(c)] = static_cast<char>(40 + block + ((c + r + n) & 31) + static_cast<int>(rnd >> 29));
        }
      f.write(y.data(), static_cast<std::streamsize>(y.size()));
      f.write(uv.data(), static_cast<std::streamsize>(uv.size()));
    }
    if (!f) { say("no room for the speed test"); return res; }
  }
  MediaInfo src;
  src.codec = "rawvideo"; src.width = W; src.height = H; src.fps = FPS; src.seconds = static_cast<double>(N) * LOOPS / FPS;
  for (const char* codec : {"h264", "hevc", "av1"}) {
    json one = {{"ok", false}, {"speed", 0.0}};
    for (auto& enc : tools_.encoders_for(codec)) {
      EncodeTarget t;
      t.codec = codec;
      auto cmd = tools_.command(raw, out, src, t, enc);
      auto at = std::find(cmd.begin(), cmd.end(), std::string("-i"));
      cmd.insert(at, {"-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", std::format("{}x{}", W, H), "-r", std::to_string(FPS), "-stream_loop", std::to_string(LOOPS - 1)});
      const int64_t t0 = steady_ms();
      auto r = run_program(cmd, 120'000);
      const double secs = std::max(0.001, static_cast<double>(steady_ms() - t0) / 1000);
      if (r.code != 0 || !tools_.probe(out)) { log_info("speed test: {} doesn't work here ({})", enc, last_line(r.err)); continue; }
      one = {{"ok", true}, {"encoder", enc}, {"speed", std::round(src.seconds / secs * 100) / 100}};
      log_info("speed test: {} runs at {:.2f}x", enc, src.seconds / secs);
      break;
    }
    res["codecs"][codec] = one;
    if (cancel_ && !run_) break;
  }
  fs::remove(raw, ec);
  fs::remove(out, ec);
  {
    std::lock_guard lk(mu_);
    test_ = res;
    learned_.clear();
  }
  host_.save("encode_test", res.dump());
  host_.save("encode_speed", "{}");
  say("Speed test done");
  return res;
}

json Encoder::status() const {
  json out;
  {
    std::lock_guard lk(mu_);
    out = {{"available", tools_.ready()}, {"state", state_text_}, {"current", current_}, {"progress", progress_},
           {"testing", testing_ || want_test_}, {"test", test_}, {"running_now", now_.load()}};
  }
  return out;
}

}  // namespace gl::server
