#include "recorder.h"
#include "thumbs.h"
#include <roapi.h>
#include <timeapi.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "clock.h"
#include "paths.h"
#include "gl/highlights.h"
#include "gl/log.h"
#include "gl/version.h"
#include "guard.h"

namespace gl {
namespace {

std::string part_name(int index, const char* ext) {
  return index == 1 ? std::string("recording.") + ext : "recording_part" + std::to_string(index) + "." + ext;
}

// What the speakers track is called once the full mix is a track of its own.
std::string speakers_name(const std::vector<int>& from) { return from.front() == 0 ? "Without your mic" : "Everything but your mic"; }

// The first track is recorded from the speakers: no mic, but music, browser and every other
// sound of the PC. Once the MP4 exists, the real full mix is made from the game, Discord and
// mic tracks (see full_mix_tracks). Tracks become Full mix, Mic, Discord, Game, Rest of
// system, and last what the speakers played.
bool make_full_mix(const fs::path& mp4, const Session& s, const std::vector<int>& from) {
  auto before = probe(mp4);
  if (from.empty() || !before || before->audio_streams != (int)s.tracks.size()) return false;
  AudioPlan plan;
  plan.mix = from;
  plan.mix_title = "Full mix";
  for (int i = 1; i < (int)s.tracks.size(); ++i) {
    plan.copy.push_back(i);
    plan.copy_titles.push_back(s.tracks[i].name);
  }
  plan.copy.push_back(0);
  plan.copy_titles.push_back(speakers_name(from));
  const fs::path tmp = fs::path(mp4.wstring() + L".mix.mp4");
  std::string err;
  const int64_t t0 = steady_ms();
  if (!cut_with_audio(mp4, tmp, 0, INT64_MAX, plan, &err)) {
    log_warn("making the full mix failed: {} (kept as it was)", err);
    return false;
  }
  auto after = probe(tmp);
  std::error_code ec;
  if (!after || after->audio_streams != before->audio_streams + 1 || std::llabs(after->duration_ms - before->duration_ms) > 2000) {
    log_warn("the full mix didn't verify (kept as it was)");
    fs::remove(tmp, ec);
    return false;
  }
  fs::remove(mp4, ec);
  fs::rename(tmp, mp4, ec);
  if (ec) { log_error("full mix rename: {}", ec.message()); return false; }
  std::string names;
  for (int i : from) names += (names.empty() ? "" : " + ") + (i ? s.tracks[i].name : std::string("speakers"));
  log_info("full mix made of {} ({} ms)", names, steady_ms() - t0);
  return true;
}

void tracks_after_full_mix(Session& s, const std::vector<int>& from) {
  auto old = s.tracks;
  s.tracks.clear();
  s.tracks.push_back({0, "Full mix", "mix"});
  for (int i = 1; i < (int)old.size(); ++i) s.tracks.push_back({i, old[i].name, old[i].source});
  s.tracks.push_back({(int)old.size(), speakers_name(from), "speakers"});
  s.extra["mix_has_mic"] = true;
  if (from.front() != 0) s.extra["mix_no_rest"] = true;
}

// Finish one session folder: MKV parts -> verified MP4, highlights, state.
void finalize_files(const fs::path& dir, Session& s, const Config* cfg) {
  int mixed = 0, made = 0;
  std::vector<int> mix_from;
  for (auto& f : s.files) {
    fs::path p = dir / f.name;
    if (p.extension() != ".mkv") continue;
    fs::path mp4 = p;
    mp4.replace_extension(".mp4");
    std::error_code ec;
    if (!fs::exists(p, ec)) {
      if (fs::exists(mp4, ec)) f.name = narrow(mp4.filename().wstring());
      continue;
    }
    std::string err;
    if (remux_to_mp4(p, mp4, &err)) {
      if (auto mi = probe(mp4)) {
        f.duration_ms = mi->duration_ms;
        if (mi->width) { f.width = mi->width; f.height = mi->height; }
      }
      fs::remove(p, ec);
      f.name = narrow(mp4.filename().wstring());
      log_info("finished {}", narrow(mp4.wstring()));
      ++made;
      if (made == 1 && !s.extra.value("mix_has_mic", false)) mix_from = full_mix_tracks(s, audio_levels_db(mp4));
      mixed += make_full_mix(mp4, s, mix_from);
    } else {
      // Keep the MKV; it plays in most players and the next start retries.
      log_error("MP4 conversion failed for {}: {} (MKV kept)", narrow(p.wstring()), err);
      if (auto mi = probe(p)) f.duration_ms = mi->duration_ms;
    }
  }
  if (made > 0 && mixed == made) tracks_after_full_mix(s, mix_from);
  // How loud each track is: shows silent tracks in the Library and in the log.
  if (!s.files.empty()) {
    auto lv = audio_levels_db(dir / widen(s.files.front().name));
    std::string line;
    for (size_t i = 0; i < lv.size(); ++i)
      line += std::format("{}{} {:.0f} dB", i ? ", " : "", i < s.tracks.size() ? s.tracks[i].name : "track " + std::to_string(i + 1), lv[i]);
    if (!lv.empty()) {
      s.extra["track_levels"] = lv;
      log_info("track levels: {}", line);
    }
  }
  const int pre = cfg ? cfg->highlight_pre_s : 30, post = cfg ? cfg->highlight_post_s : 10;
  s.highlights = build_highlights(s.markers, s.duration_ms(), pre * 1000LL, post * 1000LL);
  make_thumbnails(dir, s);  // the Library's pictures; harmless if it can't
}

}  // namespace

Recorder::~Recorder() {
  if (running_) stop();
}

bool Recorder::start(const RecordTarget& t, const Config& cfg, std::string* err) {
  cfg_ = cfg;
  target_ = t;
  stop_ = false;
  frames_ = dup_frames_ = 0;
  part_count_ = 0;
  t0_unix_ms_ = unix_ms();

  // Folder: recordings\2026-12-20_2114_lol (a suffix if that minute is taken).
  const fs::path root = paths::recordings(cfg);
  std::string id = local_stamp(t0_unix_ms_) + "_" + t.game.id;
  dir_ = root / widen(id);
  for (int n = 2; fs::exists(dir_); ++n) dir_ = root / widen(id + "_" + std::to_string(n));
  std::error_code ec;
  fs::create_directories(dir_, ec);
  if (ec) { if (err) *err = "can't create " + narrow(dir_.wstring()); return false; }

  HMONITOR mon = MonitorFromWindow(t.hwnd, MONITOR_DEFAULTTOPRIMARY);
  if (!gpu_.create(mon)) { if (err) *err = "no Direct3D 11 GPU"; return false; }
  // Capture objects live in the multithreaded apartment so the video thread can use them.
  bool cap_ok = false;
  std::thread([&] {
    RoInitialize(RO_INIT_MULTITHREADED);
    cap_ok = guarded("starting window capture", [&] { return capture_.start(t.hwnd, &gpu_); }, false);
  }).join();
  if (!cap_ok) { if (err) *err = "window capture failed to start"; return false; }

  {
    std::lock_guard lk(session_mu_);
    session_ = Session{};
    session_.id = narrow(dir_.filename().wstring());
    session_.game_id = t.game.id;
    session_.game_name = t.game.name;
    session_.started_utc = utc_iso(t0_unix_ms_);
    session_.state = SessionState::Recording;
    session_.app_build = version_full();
    session_.tracks = default_tracks();
    session_.extra["gpu"] = gpu_.adapter_name;
  }

  t0_ = qpc_100ns();
  // Audio: one encoder per track, all on the same clock as video.
  const auto tracks = default_tracks();
  for (size_t i = 0; i < tracks.size(); ++i) {
    auto enc = std::make_unique<AudioTrackEncoder>();
    const int stream = (int)i + 1;  // stream 0 is video
    enc->open(cfg.aac_kbps, [this, stream](AVPacket* p) {
      std::lock_guard lk(part_mu_);
      if (part_ && part_->mux) part_->mux->write(stream, p, {1, kAudioRate}, part_->audio_offset);
    });
    audio_.push_back(std::move(enc));
  }
  int rw = 0, rh = 0;
  recording_size(capture_.width(), capture_.height(), capture_.can_scale() ? cfg.max_height : 0, &rw, &rh);
  if (rw != (capture_.width() & ~1) || rh != (capture_.height() & ~1))
    log_info("recording at {}x{} (the game is {}x{})", rw, rh, capture_.width(), capture_.height());
  if (!open_part(rw, rh, err)) {
    capture_.stop();
    return false;
  }

  const DWORD game_pid = t.pid;
  const std::wstring mic = widen(cfg.mic_device);
  auto discord_pid = [] {
    for (auto* exe : {L"Discord.exe", L"DiscordPTB.exe", L"DiscordCanary.exe"})
      if (const DWORD pid = find_process_root(exe)) return pid;
    return DWORD{0};
  };
  for (size_t i = 0; i < tracks.size(); ++i) {
    auto src = std::make_unique<AudioCapture>();
    const auto& s = tracks[i].source;
    AudioTrackEncoder* enc = audio_[i].get();
    if (s == "mix") src->start(s, AudioKind::SystemMix, enc, t0_);
    else if (s == "mic") {
      src->set_mono(cfg.mic_mono);
      src->start(s, AudioKind::Mic, enc, t0_, {}, mic);
    }
    else if (s == "discord") {
      src->start(s, AudioKind::ProcessOnly, enc, t0_, discord_pid);  // always: everyone gets the same tracks
    } else if (s == "game") src->start(s, AudioKind::ProcessOnly, enc, t0_, [game_pid] { return game_pid; });
    else src->start(s, AudioKind::AllButProcess, enc, t0_, [game_pid] { return game_pid; });
    sources_.push_back(std::move(src));
  }

  running_ = true;
  video_thread_ = std::thread([this] { guarded("video capture", [this] { video_loop(); }); });
  std::lock_guard lk(session_mu_);
  save_session_locked();
  log_info("recording {} into {}", t.game.name, narrow(dir_.wstring()));
  return true;
}

bool Recorder::open_part(int w, int h, std::string* err) {
  auto part = std::make_unique<Part>();
  VideoSettings vs;
  vs.width = w;
  vs.height = h;
  vs.fps = std::clamp(cfg_.fps, 10, 240);
  vs.codec = cfg_.live_codec;
  vs.encoder = cfg_.encoder;
  vs.quality = cfg_.quality;
  vs.kbps = cfg_.bitrate_kbps > 0 ? cfg_.bitrate_kbps : auto_bitrate_kbps(cfg_.quality, w, h, vs.fps);
  part->video = std::make_unique<VideoEncoder>();
  if (!part->video->open(&gpu_, vs, err)) return false;

  const int index = ++part_count_;
  part->start_100ns = qpc_100ns();
  const int64_t since = part->start_100ns - t0_;
  part->first_frame = index == 1 ? 0 : since * vs.fps / 10'000'000;
  part->audio_offset = index == 1 ? 0 : since * kAudioRate / 10'000'000;
  part->file.name = part_name(index, "mkv");
  part->file.start_ms = since / 10'000;
  part->file.width = part->video->width();
  part->file.height = part->video->height();

  std::vector<MuxStream> streams;
  streams.push_back({part->video->ctx(), "Video"});
  const auto tracks = default_tracks();
  for (size_t i = 0; i < audio_.size(); ++i) streams.push_back({audio_[i]->ctx(), tracks[i].name});
  part->mux = std::make_unique<Muxer>();
  if (!part->mux->open(dir_ / widen(part->file.name), streams, err)) return false;

  {
    std::lock_guard lk(session_mu_);
    session_.encoder = part->video->name();
    session_.files.push_back(part->file);
    save_session_locked();
  }
  std::lock_guard lk(part_mu_);
  part_ = std::move(part);
  return true;
}

void Recorder::close_part() {
  std::unique_ptr<Part> p;
  {
    std::lock_guard lk(part_mu_);
    p = std::move(part_);
  }
  if (!p) return;
  const int64_t off = p->first_frame;
  p->video->flush([&](AVPacket* pkt) { p->mux->write(0, pkt, p->video->ctx()->time_base, off); });
  p->mux->close();
  std::lock_guard lk(session_mu_);
  for (auto& f : session_.files)
    if (f.name == p->file.name) f.duration_ms = (qpc_100ns() - p->start_100ns) / 10'000;
}

void Recorder::video_loop() {
  RoInitialize(RO_INIT_MULTITHREADED);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  timeBeginPeriod(1);
  const int fps = std::clamp(cfg_.fps, 10, 240);
  int64_t last_pts = -1;
  int64_t size_change_since = 0;
  while (!stop_) {
    const int64_t now = qpc_100ns();
    const int64_t pts = (now - t0_) * fps / 10'000'000;
    if (pts <= last_pts) {
      const int64_t next = t0_ + (last_pts + 1) * 10'000'000 / fps;
      const int64_t wait_ms = (next - now) / 10'000;
      Sleep((DWORD)std::clamp<int64_t>(wait_ms, 0, 20));
      continue;
    }
    Part* p;
    {
      std::lock_guard lk(part_mu_);
      p = part_.get();
    }
    if (!p) break;
    const bool fresh = capture_.grab(p->video->canvas(), p->video->width(), p->video->height());
    if (!fresh) ++dup_frames_;
    const int64_t off = p->first_frame;
    p->video->encode(pts, [&](AVPacket* pkt) { p->mux->write(0, pkt, p->video->ctx()->time_base, off); });
    ++frames_;
    // If several frames were missed (system stall), skip ahead rather than burst.
    last_pts = pts;

    // The game changed resolution: start a new part once the size settles.
    int cw = 0, ch = 0;  // the size this game window should be recorded at
    recording_size(capture_.width(), capture_.height(), capture_.can_scale() ? cfg_.max_height : 0, &cw, &ch);
    if (cw != p->video->width() || ch != p->video->height()) {
      if (!size_change_since) size_change_since = steady_ms();
      if (steady_ms() - size_change_since > 1500 && cw >= 320 && ch >= 240) {
        log_info("resolution changed to {}x{}: new part", cw, ch);
        close_part();
        std::string err;
        if (!open_part(cw, ch, &err)) {
          log_error("could not start a new part: {}", err);
          break;
        }
        size_change_since = 0;
      }
    } else {
      size_change_since = 0;
    }
    if (capture_.closed()) {
      log_info("capture: window closed");
      break;
    }
  }
  timeEndPeriod(1);
}

int64_t Recorder::elapsed_ms() const { return running_ ? (qpc_100ns() - t0_) / 10'000 : 0; }

void Recorder::add_marker(Marker m) {
  std::lock_guard lk(session_mu_);
  if (m.id.empty()) m.id = session_.next_manual_marker_id();
  session_.add_marker(std::move(m));
  // Markers are small: write at once so a crash never loses one.
  save_session_locked();
}

void Recorder::set_extra(const std::string& key, const nlohmann::json& value) {
  std::lock_guard lk(session_mu_);
  if (session_.extra.value(key, nlohmann::json()) == value) return;
  session_.extra[key] = value;
  save_session_locked();
}

Session Recorder::snapshot() const {
  std::lock_guard lk(session_mu_);
  return session_;
}

std::string Recorder::status_line() const {
  if (!running_) return "Not recording";
  std::lock_guard lk(session_mu_);
  return std::format("Recording {} \u00b7 {} \u00b7 {}x{}", format_duration(elapsed_ms()), session_.encoder,
                     session_.files.empty() ? 0 : session_.files.back().width,
                     session_.files.empty() ? 0 : session_.files.back().height);
}

void Recorder::save_session_locked() {
  std::string err;
  if (!save_session(dir_ / L"session.json", session_, &err)) log_error("session.json: {}", err);
  last_save_ = steady_ms();
}

Session Recorder::stop() {
  if (!running_) return snapshot();
  RoInitialize(RO_INIT_MULTITHREADED);  // stop() runs on a worker thread
  stop_ = true;
  if (video_thread_.joinable()) video_thread_.join();
  for (auto& s : sources_) s->stop();
  for (auto& a : audio_) a->flush();
  close_part();
  capture_.stop();
  sources_.clear();
  running_ = false;
  log_info("recorded {} frames ({} repeated)", frames_.load(), dup_frames_.load());

  Session s;
  {
    std::lock_guard lk(session_mu_);
    session_.ended_utc = utc_iso(unix_ms());
    save_session_locked();
    s = session_;
  }
  audio_.clear();
  finalize_files(dir_, s, &cfg_);
  s.state = SessionState::Complete;
  {
    std::lock_guard lk(session_mu_);
    session_ = s;
    save_session_locked();
  }
  return s;
}

void recover_sessions(const fs::path& root) {
  std::error_code ec;
  for (auto& e : fs::directory_iterator(root, ec)) {
    if (!e.is_directory()) continue;
    auto file = e.path() / L"session.json";
    auto s = load_session(file);
    if (!s || !needs_recovery(*s)) continue;
    log_warn("recovering interrupted session {}", s->id);
    finalize_files(e.path(), *s, nullptr);
    s->state = SessionState::Recovered;
    if (s->ended_utc.empty()) s->ended_utc = utc_iso(unix_ms());
    save_session(file, *s);
  }
}

}  // namespace gl
