#include "gl/clip_edit.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace gl {

ClipEdit::ClipEdit(int64_t in, int64_t out, int64_t length) : length_(std::max(length, kShortest)) {
  in_ = std::clamp<int64_t>(in, 0, length_ - kShortest);
  out_ = std::clamp<int64_t>(out, in_ + kShortest, length_);
}

void ClipEdit::begin_change() {
  State now{in_, out_, parts_};
  if (!undo_.empty() && undo_.back() == now) return;
  undo_.push_back(std::move(now));
  if (undo_.size() > 100) undo_.erase(undo_.begin());
}

void ClipEdit::undo() {
  const State now{in_, out_, parts_};
  while (!undo_.empty() && undo_.back() == now) undo_.pop_back();  // a drag that went nowhere
  if (undo_.empty()) return;
  in_ = undo_.back().in;
  out_ = undo_.back().out;
  parts_ = std::move(undo_.back().parts);
  undo_.pop_back();
}

void ClipEdit::set_in(int64_t t) {
  begin_change();
  const int64_t len = out_ - in_;
  in_ = std::clamp<int64_t>(t, 0, length_ - kShortest);
  if (in_ > out_ - kShortest) out_ = std::min(length_, in_ + len);
}

void ClipEdit::set_out(int64_t t) {
  begin_change();
  const int64_t len = out_ - in_;
  out_ = std::clamp<int64_t>(t, kShortest, length_);
  if (out_ < in_ + kShortest) in_ = std::max<int64_t>(0, out_ - len);
}

void ClipEdit::drag_in(int64_t t) { in_ = std::clamp<int64_t>(t, 0, out_ - kShortest); }
void ClipEdit::drag_out(int64_t t) { out_ = std::clamp<int64_t>(t, in_ + kShortest, length_); }

int ClipEdit::part_at(int64_t t) const {
  int n = 0;
  for (int i = 1; i < (int)parts_.size(); ++i)
    if (parts_[(size_t)i].at_ms <= t) n = i;
  return n;
}

bool ClipEdit::cut(int64_t t, const std::string& who) {
  constexpr int64_t kNear = 150;  // this close to a cut you mean that cut
  int i = part_at(t);
  if (i + 1 < (int)parts_.size() && parts_[(size_t)i + 1].at_ms - t <= kNear) ++i;
  if (parts_[(size_t)i].who == who) return false;
  begin_change();
  if (i > 0 && std::abs(t - parts_[(size_t)i].at_ms) <= kNear) {
    parts_[(size_t)i] = ClipPart{parts_[(size_t)i].at_ms, who, {}};
  } else if (t <= 0) {
    parts_[0] = ClipPart{0, who, {}};
  } else {
    // Straight into someone's part that was coming anyway? Then that one just starts sooner, sound and all.
    if (i + 1 < (int)parts_.size() && parts_[(size_t)i + 1].who == who) parts_[(size_t)i + 1].at_ms = t;
    else parts_.insert(parts_.begin() + i + 1, ClipPart{t, who, {}});
  }
  tidy();
  return true;
}

void ClipEdit::move_cut(int part, int64_t t) {
  if (part <= 0 || part >= (int)parts_.size()) return;
  constexpr int64_t kGap = 300;
  const int64_t from = parts_[(size_t)part - 1].at_ms + kGap;
  const int64_t to = (part + 1 < (int)parts_.size() ? parts_[(size_t)part + 1].at_ms : length_) - kGap;
  if (from <= to) parts_[(size_t)part].at_ms = std::clamp(t, from, to);
}

void ClipEdit::change_part(int part, const std::string& who) {
  if (part < 0 || part >= (int)parts_.size() || parts_[(size_t)part].who == who) return;
  begin_change();
  parts_[(size_t)part] = ClipPart{parts_[(size_t)part].at_ms, who, {}};
  tidy();
}

void ClipEdit::remove_cut(int part) {
  if (part <= 0 || part >= (int)parts_.size()) return;
  begin_change();
  parts_.erase(parts_.begin() + part);
  tidy();
}

void ClipEdit::one_view(const std::string& who) {
  if (parts_.size() == 1 && parts_[0].who == who) return;
  begin_change();
  ClipPart p;
  p.who = who;
  for (auto& x : parts_) if (x.who == who) { p = x; break; }
  p.at_ms = 0;
  parts_ = {p};
}

void ClipEdit::spread_mix(int part) {
  if (part < 0 || part >= (int)parts_.size()) return;
  begin_change();
  const ClipPart from = parts_[(size_t)part];
  for (auto& p : parts_) if (p.who == from.who) p.mix = from.mix;
}

void ClipEdit::set_view(int part, float pan, bool whole) {
  if (part < 0 || part >= (int)parts_.size()) return;
  parts_[(size_t)part].pan = std::clamp(pan, 0.f, 1.f);
  parts_[(size_t)part].whole = whole;
}

void ClipEdit::tidy() {  // two parts of the same person in a row are one
  for (size_t i = 1; i < parts_.size();)
    if (parts_[i].who == parts_[i - 1].who) parts_.erase(parts_.begin() + (std::ptrdiff_t)i);
    else ++i;
}

std::vector<ClipEdit::Piece> ClipEdit::pieces() const {
  std::vector<Piece> out;
  for (int i = 0; i < (int)parts_.size(); ++i) {
    const int64_t a = i ? std::max(in_, parts_[(size_t)i].at_ms) : in_;
    const int64_t b = i + 1 < (int)parts_.size() ? std::min(out_, parts_[(size_t)i + 1].at_ms) : out_;
    if (b > a) out.push_back({a, b, i});
  }
  return out;
}

// ---------------------------------------------------------------- its sound

const char* sound_name(ClipSound s) {
  switch (s) {
    case ClipSound::Game: return "Game";
    case ClipSound::Discord: return "Discord";
    case ClipSound::Mic: return "Mic";
    case ClipSound::Rest: return "Rest of system";
    default: return "Everything";
  }
}

std::vector<ClipTrack> clip_tracks(const Session& s) {
  auto at = [&](const char* source) {
    for (size_t i = 0; i < s.tracks.size(); ++i) if (s.tracks[i].source == source) return (int)i;
    return -1;
  };
  auto level = [&](int i) {
    const auto it = s.extra.find("track_levels");
    if (it == s.extra.end() || !it->is_array() || i < 0 || i >= (int)it->size() || !(*it)[(size_t)i].is_number()) return 1.0;  // not measured
    return (*it)[(size_t)i].get<double>();
  };
  constexpr double kSilent = -60;
  const int mix = at("mix"), mic = at("mic"), discord = at("discord"), game = at("game"), rest = at("system"), speakers = at("speakers");
  const int whole = speakers >= 0 ? speakers : mix;
  std::vector<ClipTrack> out;
  auto add = [&](int track, ClipSound kind) { if (track >= 0) out.push_back({track, kind}); };
  // Some games won't let their sound be recorded on its own: it's silence there, but it was in the speakers.
  const bool no_game = game < 0 || (level(game) < kSilent && whole >= 0 && level(whole) >= kSilent);
  if (!no_game) {
    add(game, ClipSound::Game);
    add(discord, ClipSound::Discord);
    add(mic, ClipSound::Mic);
    add(rest, ClipSound::Rest);
  } else {
    add(std::max(0, whole), ClipSound::All);
    if (speakers >= 0 || !s.extra.value("mix_has_mic", false)) add(mic, ClipSound::Mic);
  }
  return out;
}

// ---------------------------------------------------------------- saving

const char* to_string(ClipQuality q) { return q == ClipQuality::Original ? "original" : q == ClipQuality::Medium ? "medium" : q == ClipQuality::Small ? "small" : "high"; }
const char* to_string(ClipFormat f) { return f == ClipFormat::Mp4Av1 ? "av1" : f == ClipFormat::Mkv ? "mkv" : "mp4"; }
ClipQuality clip_quality_from(std::string_view s) {
  return s == "original" ? ClipQuality::Original : s == "medium" ? ClipQuality::Medium : s == "small" ? ClipQuality::Small : ClipQuality::High;
}
ClipFormat clip_format_from(std::string_view s) { return s == "av1" ? ClipFormat::Mp4Av1 : s == "mkv" ? ClipFormat::Mkv : ClipFormat::Mp4; }

std::string file_name_for(const std::string& title) {
  std::string out;
  for (unsigned char c : title) {
    if (c < 32 || c == 127 || std::string_view("<>:\"/\\|?*").find((char)c) != std::string_view::npos) c = ' ';
    if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
    out.push_back((char)c);
  }
  if (out.size() > 120) {
    size_t end = 120;
    while (end > 0 && ((unsigned char)out[end] & 0xC0) == 0x80) --end;  // not through the middle of a letter
    out.resize(end);
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  // Names Windows keeps for itself, whatever comes after the dot.
  std::string first = out.substr(0, out.find('.'));
  for (auto& c : first) c = (char)std::toupper((unsigned char)c);
  const bool port = first.size() == 4 && (first.starts_with("COM") || first.starts_with("LPT")) && first[3] >= '1' && first[3] <= '9';
  if (port || first == "CON" || first == "PRN" || first == "AUX" || first == "NUL") out = "Clip " + out;
  return out.empty() ? "Clip" : out;
}

namespace {
int even(double v) { return std::max(2, (int)std::lround(v / 2) * 2); }

// H.264 that looks good in a fast game: about this much for 1080p60, less for fewer pixels, and not quite in step with them.
int good_kbps(int w, int h, int fps) {
  const double px = (double)w * h / (1920.0 * 1080.0), f = fps / 60.0;
  return (int)std::lround(12000 * std::pow(px, 0.8) * std::pow(f, 0.65));
}
}  // namespace

ClipOutput plan_clip(const ClipSaving& s, int64_t length_ms, int src_w, int src_h, int src_fps, int src_kbps, bool one_view, int limit_bytes) {
  ClipOutput o;
  const double sec = std::max<int64_t>(length_ms, 1) / 1000.0;
  src_w = std::max(src_w, 2);
  src_h = std::max(src_h, 2);
  src_fps = std::max(src_fps, 1);
  auto size = [&](int h, int fps) {
    o.height = std::min(h, src_h);
    if (o.height != src_h) o.height = even(o.height);
    o.width = o.height == src_h ? src_w : even((double)src_w * o.height / src_h);
    o.fps = std::min(fps, src_fps);
  };
  auto weigh = [&] { o.bytes = (int64_t)((o.video_kbps + o.audio_kbps) * 1000.0 / 8 * sec); };
  if (s.discord) {
    // 5% stays free: the encoder doesn't hit a size to the byte, and the file has some words around the picture.
    const double room = limit_bytes * 0.95 * 8 / 1000 / sec;
    o.audio_kbps = room > 900 ? 160 : room > 350 ? 96 : 64;
    const double video = std::max(60.0, room - o.audio_kbps);
    struct Step { int h, fps; double from; int soft; };  // kbit/s from which this still looks right
    static constexpr Step kSteps[] = {{1080, 60, 5200, 0}, {900, 60, 3900, 0}, {720, 60, 2500, 0}, {720, 30, 1300, 1}, {480, 30, 600, 2}, {360, 30, 0, 3}};
    for (auto& k : kSteps)
      if (video >= k.from || k.from == 0) {
        size(k.h, k.fps);
        o.softness = k.soft;
        break;
      }
    o.video_kbps = (int)std::min(video, good_kbps(o.width, o.height, o.fps) * 1.15);
    weigh();
    return o;
  }
  switch (s.quality) {
    case ClipQuality::Original: size(src_h, src_fps); break;
    case ClipQuality::High: size(1080, 60); break;
    case ClipQuality::Medium: size(720, 60); break;
    case ClipQuality::Small: size(720, 30); break;
  }
  const bool av1 = s.format == ClipFormat::Mp4Av1;
  if (s.quality == ClipQuality::Original) {
    o.copy_video = one_view && !av1;
    o.video_kbps = src_kbps > 0 ? src_kbps : good_kbps(o.width, o.height, o.fps) * 3 / 2;
    if (av1) o.video_kbps = o.video_kbps * 6 / 10;
  } else {
    double k = good_kbps(o.width, o.height, o.fps) * (s.quality == ClipQuality::Small ? 0.8 : 1.0) * (av1 ? 0.6 : 1.0);
    if (src_kbps > 0) k = std::min<double>(k, src_kbps);  // more than went in can't look better
    o.video_kbps = (int)k;
  }
  if (s.format == ClipFormat::Mkv) o.audio_kbps = 160 * 4;  // every sound on a track of its own
  weigh();
  return o;
}

CropRect crop_to_fill(int w, int h, double aspect, float pan) {
  CropRect r{0, 0, w, h};
  if (w <= 0 || h <= 0 || aspect <= 0) return r;
  pan = std::clamp(pan, 0.f, 1.f);
  const double have = (double)w / h;
  if (std::abs(have - aspect) < 0.01 * aspect) return r;
  if (have > aspect) {
    r.w = std::min(w, even(h * aspect));
    r.x = (int)std::lround((w - r.w) * pan / 2.0) * 2;
    r.x = std::min(r.x, w - r.w);
  } else {
    r.h = std::min(h, even(w / aspect));
    r.y = (int)std::lround((h - r.h) * pan / 2.0) * 2;
    r.y = std::min(r.y, h - r.h);
  }
  return r;
}

}  // namespace gl
