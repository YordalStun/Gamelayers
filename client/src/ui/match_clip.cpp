// Making a clip out of a recording: set where it starts and ends while it plays, mix its sound, watch it
// before it's saved. And full screen, where all of it goes away when nobody touches anything.
#include "ui/ambience.h"
#include "ui/library.h"
#include "ui/library_parts.h"
#include <algorithm>
#include <cmath>
#include <format>
#include "gl/background.h"
#include "gl/log.h"
#include "gl/util.h"
#include "ui/svg_path.h"
#include "../guard.h"

namespace gl::ui {

const char* const kIconSpeaker = "M4 9.5h3.5L12 5.5v13l-4.5-4H4Z";
const char* const kIconSound = "M15.5 9a4.2 4.2 0 0 1 0 6M18 6.5a7.8 7.8 0 0 1 0 11";
const char* const kIconSilent = "M16 9.5l5 5M21 9.5l-5 5";
const char* const kIconSliders = "M6 4v6M6 15v5M3 12.5h6M12 4v3M12 12v8M9 9.5h6M18 4v9M18 18v2M15 15.5h6";

// A picture made of lines, 24 x 24, drawn `size` large.
void icon(Canvas& c, const char* d, float x, float y, float size, UINT32 col, float a, bool filled, float width) {
  static std::map<const char*, ComPtr<ID2D1PathGeometry>> known;
  auto& g = known[d];
  if (!g) g = svg_path(d);
  if (!g) return;
  static ComPtr<ID2D1StrokeStyle> round;
  if (!round) d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
  D2D1_MATRIX_3X2_F was;
  c.rt()->GetTransform(&was);
  c.rt()->SetTransform(D2D1::Matrix3x2F::Scale(size / 24, size / 24) * D2D1::Matrix3x2F::Translation(x, y) * was);
  if (filled) c.rt()->FillGeometry(g.Get(), c.brush(col, a));
  else c.rt()->DrawGeometry(g.Get(), c.brush(col, a), width, round.Get());
  c.rt()->SetTransform(was);
}

// Cyan at `a`, violet at `b`: how loud it is right now.
void meter(Canvas& c, D2D1_RECT_F r, D2D1_POINT_2F a, D2D1_POINT_2F b) {
  if (r.right <= r.left || r.bottom <= r.top) return;
  const D2D1_GRADIENT_STOP st[3] = {{0.f, rgb(0x22D3EE)}, {0.6f, rgb(0x7C8CF6)}, {1.f, rgb(0xA855F7)}};
  ComPtr<ID2D1GradientStopCollection> stops;
  ComPtr<ID2D1LinearGradientBrush> br;
  if (FAILED(c.rt()->CreateGradientStopCollection(st, 3, &stops)) || FAILED(c.rt()->CreateLinearGradientBrush({a, b}, stops.Get(), &br))) return;
  c.rt()->FillRoundedRectangle({r, 4, 4}, br.Get());
}

// Half as loud is still a long way up.
float loudness(const std::vector<float>& levels, int track) {
  const float v = track >= 0 && (size_t)track < levels.size() ? levels[(size_t)track] : 0.f;
  return std::clamp(((v > 0 ? 20 * std::log10(v) : -60.f) + 54) / 54, 0.f, 1.f);
}

namespace {

constexpr float kLineH = 34, kRunH = 44, kStripH = 60, kRulerH = 20, kActsH = 40;
constexpr ULONGLONG kQuietMs = 2400;  // full screen: this long without a touch, and only the video is left

constexpr const char* kIconBack = "M12 5a8 8 0 1 1-7.6 5.5M12 1.5 8.4 5 12 8.5";
constexpr const char* kIconOn = "M12 5a8 8 0 1 0 7.6 5.5M12 1.5 15.6 5 12 8.5";
constexpr const char* kIconFull = "M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5";
constexpr const char* kIconSmall = "M9 4v5H4M20 9h-5V4M15 20v-5h5M4 15h5v5";
constexpr const char* kIconPlay = "M7 4.5 20 12 7 19.5Z";
constexpr const char* kIconPause = "M7 5h3.6v14H7ZM13.4 5H17v14h-3.6Z";

// Behind the buttons over a video: nothing at the top, dark enough to read on from the timeline down.
void shade(Canvas& c, float top, float W, float bottom) {
  c.fade({0, top, W, top + 74}, 0x05040C, 0.f, 0.74f);
  c.fade({0, top + 74, W, bottom}, 0x05040C, 0.74f, 0.95f);
}

float key_w(Canvas& c, const wchar_t* key) { return key ? c.text_width(key, 12, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 13 : 0; }
float button_w(Canvas& c, const std::wstring& t, bool with_icon = false, const wchar_t* key = nullptr) {
  return c.text_width(t, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 30 + (with_icon ? 28 : 0) + (key ? key_w(c, key) + 8 : 0);
}

}  // namespace

std::wstring tenths(int64_t ms) {
  ms = std::max<int64_t>(0, ms);
  const int64_t s = ms / 1000;
  const auto t = std::format(L"{:02}.{}", s % 60, ms % 1000 / 100);
  return s >= 3600 ? std::format(L"{}:{:02}:{}", s / 3600, s / 60 % 60, t) : std::format(L"{}:{}", s / 60, t);
}

HCURSOR cursor_for(int id) {
  const bool sideways = id == H_CLIP_IN || id == H_CLIP_OUT || id == H_PIECE || id == H_CUT;
  return LoadCursorW(nullptr, sideways ? IDC_SIZEWE : id == H_SAVE_NAME ? IDC_IBEAM : id ? IDC_HAND : IDC_ARROW);
}

// ---------------------------------------------------------------- on and off

void LibraryWindow::start_clip_mode() {
  measure_tracks();
  const Entry* e = match();
  if (!e || e->s.state == SessionState::Recording) return;
  const int64_t dur = std::max<int64_t>(ClipEdit::kShortest, e->s.duration_ms());
  int64_t mid = dur / 2;
  if (player_.is_open()) mid = pos_ms();
  else if (!e->s.highlights.empty()) mid = (e->s.highlights[0].start_ms + e->s.highlights[0].end_ms) / 2;
  // Still inside the clip you were working on? Then that one goes on.
  const bool same = clip_.match == e->s.id && mid >= clip_.edit.in() && mid <= clip_.edit.out();
  if (clip_.match != e->s.id || mid < clip_.edit.in() || mid > clip_.edit.out()) {
    const int64_t in = std::clamp<int64_t>(mid - 15'000, 0, std::max<int64_t>(0, dur - ClipEdit::kShortest));
    clip_.edit = ClipEdit(in, std::clamp<int64_t>(mid + 15'000, in + ClipEdit::kShortest, dur), dur);
    clip_.match = e->s.id;
    const auto [sw, sh] = picture_size();
    // A super wide screen fills the clip like every other video. A screen that's nearly as wide as that keeps its own shape.
    clip_.edit.set_view(0, 0.5f, !is_wide(sw, sh));
  }
  // With everyone's view on, a clip can go from one to the other. It starts with the one that's big now.
  if (!multicam_ || !same || !clip_.edit.crew()) {
    clip_.edit.one_view(owner_of(angle_id_));
    if (multicam_) clip_.edit.set_view(0, 0.5f, false);  // next to the others it fills the frame like they do
  }
  clip_.on = true;
  clip_.preview = false;
  clip_.shown = clip_.edit.part_at(mid);
  clip_.sel = clip_.pressed = -1;
  fit_strip();
  int64_t at = std::clamp<int64_t>(mid, 0, dur);
  if (!player_.is_open() && !demo_here_ && open_at(&at, true)) player_.show(at);
  set_pace();
  hear();
}

void LibraryWindow::stop_clip_mode() {
  if (!clip_.on) return;
  clip_.on = clip_.preview = clip_.mixer_open = false;
  clip_.sound = nullptr;
  clip_.sounds.clear();
  player_.mute(false);
  player_.piece({0, 0, 1, 1});
  set_pace();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// How often the page looks where the video is.
void LibraryWindow::set_pace() {
  if (player_.is_open() || clip_.on) SetTimer(hwnd_, TIMER_PLAYHEAD, clip_.on || drag_ ? 33 : full_ ? 50 : 100, nullptr);
}

// The close-up shows the clip with a little room on both sides.
void LibraryWindow::fit_strip() {
  const int64_t len = clip_.edit.out() - clip_.edit.in(), room = std::clamp<int64_t>(len / 4, 4000, 60'000);
  clip_.from = std::max<int64_t>(0, clip_.edit.in() - room);
  clip_.to = std::min(clip_.edit.length(), clip_.edit.out() + room);
}

// How large the picture of the view you're seeing is.
std::pair<int, int> LibraryWindow::picture_size() const {
  const Frame f = frame_of(angle_id_, pos_ms());
  return {f.in.w, f.in.h};
}

bool LibraryWindow::is_wide(int w, int h) { return h > 0 && (double)w / h > 1.9; }

// ---------------------------------------------------------------- its sound

std::vector<ClipTrack> LibraryWindow::sound_tracks() const { return tracks_of(angle_id_); }

std::vector<ClipTrack> LibraryWindow::tracks_of(const std::string& id) const {
  const Entry* e = match();
  if (e && id.empty()) return clip_tracks(e->s);
  for (auto& v : crew().videos) if (v.id == id) return clip_tracks(v.tracks);
  return {{0, ClipSound::All}};
}

// What the sliders say, while it plays: the video itself is silent then, and the tracks play next to it.
void LibraryWindow::hear() {
  if (!clip_.on || !player_.is_open()) return;
  player_.mute(true);
  const bool on = player_.playing() && !player_.seeking() && scrub_ < 0;
  // Which files are heard, and where each of them starts in this match.
  std::map<fs::path, int64_t> want{{player_.file(), INT64_MIN}};
  if (crew_clip()) {
    const int64_t t = pos_ms();
    for (auto& p : clip_.edit.pieces()) {
      if (std::llabs(p.from_ms - t) > 30'000 && !(p.from_ms <= t && t < p.to_ms)) continue;  // not for a while yet
      if (const Source s = source_of(view_in_clip(p.part, p.from_ms), p.from_ms); !s.file.empty()) want.emplace(s.file, s.start_ms);
    }
  }
  std::erase_if(clip_.sounds, [&](auto& s) { return !want.contains(s.first); });
  for (auto& [file, start] : want) {
    auto& p = clip_.sounds[file];
    if (!p) {
      p = std::make_unique<SoundPlayer>();
      if (!p->open(file)) log_warn("clip editor: no sound from this recording");
    }
    if (file == player_.file()) {
      clip_.sound = p.get();
      continue;
    }
    p->volumes(std::vector<float>(kClipSounds + 1, 0.f));
    const int64_t at = pos_ms() - start;
    p->follow(std::max<int64_t>(0, at), on && at >= 0);
  }
  std::vector<float> v;
  std::vector<bool> mono;
  const ClipMix& m = clip_.edit.mix(part_now());
  for (auto& t : sound_tracks()) {
    if ((int)v.size() <= t.track) { v.resize((size_t)t.track + 1, 0.f); mono.resize(v.size(), false); }
    v[(size_t)t.track] = m.loud(t.kind);
    mono[(size_t)t.track] = t.kind == ClipSound::Mic && (mic_mono_ || !angle_id_.empty());
  }
  clip_.sound->volumes(v, mono);
  clip_.sound->follow(player_.position_ms(), on);
}

// ---------------------------------------------------------------- moving through the recording

void LibraryWindow::go_to(int64_t t) {
  const Entry* e = match();
  if (!e) return;
  t = std::clamp<int64_t>(t, 0, std::max<int64_t>(0, e->s.duration_ms() - 100));
  if (clip_.preview && (t < clip_.edit.in() || t > clip_.edit.out())) clip_.preview = false;
  const bool on = player_.is_open() && player_.playing();
  int64_t at = t;
  if (!open_at(&at)) return;
  if (on) {
    player_.seek(at);
    player_.play();
  } else {
    player_.show(at);
  }
  for (auto& c : cams_) c.jump = true;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

static int64_t strip_time(const D2D1_RECT_F& r, int64_t from, int64_t to, float x) {
  return from + (int64_t)((double)(to - from) * std::clamp((x - r.left) / std::max(1.f, r.right - r.left), 0.f, 1.f));
}

void LibraryWindow::press(HWND h, Canvas& c, float x, float y) {
  mouse_x_ = press_x_ = x;
  mouse_y_ = y;
  dragged_ = false;
  const auto* hit = c.hit_at(x, y);
  drag_ = D_NONE;
  if (save_.open) save_.typing = hit && hit->id == H_SAVE_NAME;
  if (!hit) return;
  switch (hit->id) {
    case H_TIMELINE: drag_ = D_LINE; break;
    case H_STRIP: drag_ = D_STRIP; clip_.pressed = -1; break;
    case H_PART: drag_ = D_STRIP; clip_.pressed = hit->arg; break;
    case H_CUT: drag_ = D_CUT; clip_.cut = hit->arg; clip_.edit.begin_change(); break;
    case H_CLIP_IN: drag_ = D_IN; clip_.edit.begin_change(); break;
    case H_CLIP_OUT: drag_ = D_OUT; clip_.edit.begin_change(); break;
    case H_FADER: drag_ = D_FADER; clip_.held = hit->arg; clip_.held_part = part_now(); clip_.edit.begin_change(); break;
    case H_PIECE: drag_ = D_PIECE; clip_.held_part = part_now(); clip_.edit.begin_change(); break;
    case H_SAVE_NAME: drag_ = D_NAME; save_.name.mouse_down(x, GetKeyState(VK_SHIFT) < 0); break;
  }
  if (!drag_) return;
  SetCapture(h);
  if (drag_ == D_FADER || drag_ == D_PIECE) drag_to(x, y);
  set_pace();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::moved(HWND h, Canvas& c, float x, float y) {
  mouse_x_ = x;
  mouse_y_ = y;
  if (drag_) {
    const bool line = drag_ == D_LINE || drag_ == D_STRIP || drag_ == D_IN || drag_ == D_OUT || drag_ == D_CUT;
    if (!dragged_ && line) {
      if (std::fabs(x - press_x_) < 3) return;
      dragged_ = true;
      // The picture follows the mouse, and it goes on playing when you let go.
      was_on_ = !player_.is_open() || player_.playing();
      if (player_.is_open()) player_.pause();
      clip_.preview = false;
    }
    drag_to(x, y);
    InvalidateRect(hwnd_, nullptr, FALSE);
    return;
  }
  if (!tracking_) {
    TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
    TrackMouseEvent(&t);
    tracking_ = true;
  }
  const auto* hit = c.hit_at(x, y);
  const int id = hit ? hit->id : 0, arg = hit ? hit->arg : 0;
  SetCursor(cursor_for(id));
  if (id && (id != hover_id_ || arg != hover_arg_) && id != H_TIMELINE && id != H_STRIP) ambience().tick();
  if (id != hover_id_ || arg != hover_arg_ || id == H_TIMELINE || id == H_STRIP) {
    hover_id_ = id;
    hover_arg_ = arg;
    InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void LibraryWindow::drag_to(float x, float y) {
  switch (drag_) {
    case D_LINE: scrub_ = time_at(x); break;
    case D_STRIP: scrub_ = strip_time(clip_.strip, clip_.from, clip_.to, x); break;
    case D_CUT:
      clip_.edit.move_cut(clip_.cut, strip_time(clip_.strip, clip_.from, clip_.to, x));
      scrub_ = clip_.edit.parts()[(size_t)clip_.cut].at_ms;
      break;
    case D_IN:
      clip_.edit.drag_in(strip_time(clip_.strip, clip_.from, clip_.to, x));
      scrub_ = clip_.edit.in();
      break;
    case D_OUT:
      clip_.edit.drag_out(strip_time(clip_.strip, clip_.from, clip_.to, x));
      scrub_ = clip_.edit.out();
      break;
    case D_FADER: {
      const auto& r = clip_.fader[(size_t)clip_.held];
      float v = clip_.upright ? 1 - (y - r.top - 10) / std::max(1.f, r.bottom - r.top - 20) : (x - r.left - 9) / std::max(1.f, r.right - r.left - 18);
      v = std::clamp(v, 0.f, 1.f);
      if (v > 0.97f) v = 1;
      if (v < 0.03f) v = 0;
      auto& m = clip_.edit.mix(held_part());
      m.volume[(size_t)clip_.held] = std::round(v * 100) / 100;
      m.muted[(size_t)clip_.held] = false;
      hear();
      return;
    }
    case D_PIECE: {
      const auto& r = clip_.piece;
      const auto [sw, sh] = picture_size();
      const CropRect k = crop_to_fill(sw, sh, 16.0 / 9, 0);
      const float w = (r.right - r.left) * (float)k.w / (float)std::max(1, sw), room = (r.right - r.left) - w;
      const int part = held_part();
      clip_.edit.set_view(part, room > 1 ? (x - r.left - w / 2) / room : 0.5f, false);
      return;
    }
    case D_NAME: save_.name.mouse_drag(x); return;
  }
  send_scrub();
}

// A player can only go to so many places a second. The last one always arrives, see clip_tick.
void LibraryWindow::send_scrub() {
  if (scrub_ < 0 || scrub_ == scrub_sent_ || clip_.demo) return;
  const ULONGLONG now = GetTickCount64();
  if (now - scrub_at_ < 70 || ((player_.seeking() || player_.showing()) && now - scrub_at_ < 350)) return;
  int64_t at = scrub_;
  if (!open_at(&at, true)) return;
  player_.show(at);
  scrub_sent_ = scrub_;
  scrub_at_ = now;
}

void LibraryWindow::release(Canvas& c, float x, float y) {
  const int d = drag_;
  drag_ = D_NONE;
  if (d) ReleaseCapture();
  if (d == D_FADER || d == D_PIECE || d == D_NAME) return InvalidateRect(hwnd_, nullptr, FALSE), void();
  if (!d) return click(c, x, y);
  if (!dragged_) {
    if (d == D_LINE) click(c, x, y);
    else if (d == D_CUT) go_to(clip_.edit.parts()[(size_t)clip_.cut].at_ms);
    else if (d == D_STRIP && clip_.pressed >= 0) {
      clip_.sel = clip_.pressed;
      go_to(strip_time(clip_.strip, clip_.from, clip_.to, x));
    } else go_to(d == D_IN ? clip_.edit.in() : d == D_OUT ? clip_.edit.out() : strip_time(clip_.strip, clip_.from, clip_.to, x));
    set_pace();
    return;
  }
  dragged_ = false;
  int64_t t = std::max<int64_t>(0, scrub_);
  scrub_ = scrub_sent_ = -1;
  if (d == D_IN || d == D_OUT) fit_strip();
  // Let go of the end while it was playing: the last bit of the clip, to hear if it ends right.
  if (d == D_OUT && was_on_) t = std::max(clip_.edit.in(), clip_.edit.out() - 2000);
  if (d == D_CUT && was_on_) t = std::max<int64_t>(0, t - 1500);  // and a cut from just before it
  if (was_on_) play_from(t);
  else {
    int64_t at = t;
    if (open_at(&at, true)) player_.show(at);
    for (auto& v : cams_) v.jump = true;
  }
  set_pace();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::clip_tick() {
  // Held against the end of the close-up: it moves along.
  if ((drag_ == D_IN || drag_ == D_OUT) && dragged_) {
    const int64_t step = std::max<int64_t>(20, (clip_.to - clip_.from) / 60);
    if (mouse_x_ < clip_.strip.left + 2 && clip_.from > 0) clip_.from = std::max<int64_t>(0, clip_.from - step);
    else if (mouse_x_ > clip_.strip.right - 2 && clip_.to < clip_.edit.length()) clip_.to = std::min(clip_.edit.length(), clip_.to + step);
    drag_to(mouse_x_, mouse_y_);
  }
  send_scrub();
  frame_picture();
  if (!clip_.on) return;
  follow_cuts();
  if (clip_.preview) {
    const int64_t t = pos_ms();
    if (!player_.wants_play()) clip_.preview = false;
    else if (t >= clip_.edit.out()) {
      player_.pause();
      clip_.preview = false;
      toast(L"That\u2019s the clip");
    }
  }
  hear();
}

// While a clip is made you see the piece that will be in it. Next to each other everyone's view fills its
// place, whatever shape their screen has.
void LibraryWindow::frame_picture() {
  if (!player_.is_open()) return;
  const int64_t t = pos_ms();
  const auto& parts = clip_.edit.parts();
  const ClipPart& p = parts[(size_t)part_now()];
  player_.piece(clip_.on ? piece_of(angle_id_, t, p.pan, p.whole) : piece_of(angle_id_, t, 0.5f, !multicam_));
  for (auto& c : cams_) {
    if (!c.p || !c.p->is_open()) continue;
    float pan = 0.5f;
    if (clip_.on) for (auto& o : parts) if (o.who == owner_of(c.id)) pan = o.pan;
    c.p->piece(piece_of(c.id, t, pan, false));
  }
}

// ---------------------------------------------------------------- clicks and keys

bool LibraryWindow::clip_click(int id, int arg) {
  switch (id) {
    case H_STEP: go_to(pos_ms() + arg * 1000); return true;
    case H_FULL: go_full(!full_); return true;
  }
  if (!clip_.on) return false;
  if (crew_click(id, arg)) return true;
  const int part = part_now();
  switch (id) {
    case H_SET_IN:
      clip_.edit.set_in(pos_ms());
      fit_strip();
      toast(L"Clip starts at " + tenths(clip_.edit.in()));
      return true;
    case H_SET_OUT:
      clip_.edit.set_out(pos_ms());
      fit_strip();
      toast(L"Clip ends at " + tenths(clip_.edit.out()));
      return true;
    case H_UNDO:
      if (clip_.edit.can_undo()) {
        clip_.edit.undo();
        clip_.sel = -1;
        if (clip_.edit.crew() && !multicam_) crew_mode(true);  // the cuts are back, so everyone is
        fit_strip();
        toast(L"Undone");
      }
      return true;
    case H_CLIP_PREVIEW:
      if (clip_.preview) {
        clip_.preview = false;
        player_.pause();
      } else {
        play_from(clip_.edit.in());
        clip_.preview = player_.is_open();
      }
      return true;
    case H_MUTE: {
      clip_.edit.begin_change();
      auto& m = clip_.edit.mix(part);
      if (m.muted[(size_t)arg] || m.volume[(size_t)arg] > 0) m.muted[(size_t)arg] = !m.muted[(size_t)arg];
      else m.volume[(size_t)arg] = 1;  // it was at zero: a click on the speaker means "on"
      hear();
      return true;
    }
    case H_MIX_RESET:
      clip_.edit.begin_change();
      clip_.edit.mix(part) = {};
      hear();
      return true;
    case H_WHOLE: {
      const float pan = clip_.edit.parts()[(size_t)part].pan;
      clip_.edit.begin_change();
      clip_.edit.set_view(part, pan, arg != 0);
      frame_picture();
      return true;
    }
    case H_SOUND: clip_.mixer_open = !clip_.mixer_open; return true;
    case H_CLIP_CANCEL: stop_clip_mode(); return true;
    case H_CLIP_SAVE: open_save(); return true;
  }
  return false;
}

bool LibraryWindow::clip_key(WPARAM k) {
  if (page_ != Page::Match) return false;
  const bool ctrl = GetKeyState(VK_CONTROL) < 0;
  if (k == VK_ESCAPE && full_) { go_full(false); return true; }
  if (k == VK_ESCAPE && clip_.on) { stop_clip_mode(); return true; }
  if (k == VK_BACK && clip_.on) return true;  // not out of the clip by accident
  if (ctrl) return k == 'Z' && clip_click(H_UNDO, 0);
  if (crew_clip() && k >= '1' && k <= '9') return crew_click(H_CUT_TO, (int)(k - '1')), true;
  if (crew_clip() && k == VK_DELETE) return crew_click(H_CUT_REMOVE, 0), true;
  switch (k) {
    case VK_LEFT:
    case VK_RIGHT:
      if (!player_.is_open()) return false;
      go_to(pos_ms() + (k == VK_LEFT ? -10'000 : 10'000));
      return true;
    case 'F':
    case VK_F11: go_full(!full_); return true;
    case 'I': return clip_click(H_SET_IN, 0);
    case 'O': return clip_click(H_SET_OUT, 0);
  }
  return false;
}

// ---------------------------------------------------------------- drawing: the page

float LibraryWindow::deck_height() const { return kLineH + 8 + kRunH + (clip_.on ? 10 + kStripH + 4 + kRulerH + 8 + kActsH + wave_height() + part_height() : 0); }

void LibraryWindow::paint_clip(const Entry& e) {
  const float W = cv_.width(), H = cv_.height();
  float y = kHead + 14;
  const std::wstring back = L"\u2039  Back to the recording";
  const float bw = cv_.text_width(back, 14);
  cv_.text(back, {kPad, y, kPad + bw + 4, y + 28}, 14, hover_id_ == H_CLIP_CANCEL ? kCyan : kMuted);
  cv_.hit({kPad, y, kPad + bw + 4, y + 28}, H_CLIP_CANCEL);
  const std::wstring champ = shows_kda(e.stats) ? headline(e.stats) : L"";
  const std::wstring what = w(e.s.game_name) + (champ.empty() ? L"" : L", " + champ) + L", " + when(e.s);
  cv_.text(L"Make a clip", {kPad, y, W - kPad, y + 28}, 17, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  float xr = W - kPad;
  if (multicam_ || faces().size() > 1) {  // friends were there: their views can be in it too
    const std::wstring t = multicam_ ? L"Only my view" : L"\u25b6  Multicam";
    const float pw = cv_.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 28;
    pill({xr - pw, y, xr, y + 28}, t, H_MULTICAM, 0, !multicam_);
    xr -= pw + 14;
  }
  cv_.text(what, {W / 2 + 70, y, xr, y + 28}, 13.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
  y += 38;

  // The video and the mixer beside it, as large as the window allows.
  const float deck = deck_height(), room_h = H - y - 14 - deck - 14, room_w = W - 2 * kPad;
  if (crew_clip() && grid_) {
    paint_views(cv_, {kPad, y, W - kPad, y + std::max(120.f, room_h)}, true, false);
    paint_deck(cv_, {kPad, H - 14 - deck, W - kPad, H - 14}, e);
    return;
  }
  const float vh = std::max(120.f, std::min(room_h, (room_w - 268 - 16) * 9 / 16)), vw = vh * 16 / 9;
  const float mw = std::clamp(room_w - vw - 16, 240.f, 420.f), x0 = kPad + std::max(0.f, room_w - vw - 16 - mw) / 2;
  video_ = {x0, y, x0 + vw, y + vh};
  cv_.fill(video_, 0x000000, 1, 10);
  if (demo_here_ && multicam_) paint_tile(cv_, video_, angle_id_);
  else if (!player_.is_open()) {
    if (!cv_.picture(thumb_of(e.folder, e.s), video_, 10, 0.85f)) cv_.hgrad(video_, 0x1C1836, 0x2A1F4F, 1, 10);
    cv_.hit(video_, H_PLAY);
  }
  if (crew_clip())  // whose view it is: the same colour as in the list and on the strip
    for (auto& f : faces()) if (f.who == owner_of(angle_id_)) cv_.stroke({video_.left - 2.5f, video_.top - 2.5f, video_.right + 2.5f, video_.bottom + 2.5f}, f.color, 1, 11, 3);
  const D2D1_RECT_F beside{x0 + vw + 16, y, x0 + vw + 16 + mw, y + vh};
  if (crew_clip()) paint_views(cv_, beside, false, false);
  else paint_mixer(cv_, beside);
  paint_deck(cv_, {kPad, H - 14 - deck, W - kPad, H - 14}, e);
}

D2D1_RECT_F LibraryWindow::deck_button(Canvas& c, D2D1_RECT_F r, const std::wstring& t, int id, int arg, const char* pic, const wchar_t* key, bool accent, bool on) {
  const bool hov = on && hover_id_ == id && hover_arg_ == arg;
  const float a = on ? 1.f : 0.4f, h = r.bottom - r.top;
  if (accent) c.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.9f, 12);
  else c.fill(r, hov ? kPanel2 : kPanel, full_ ? 0.92f : 1.f, 12);
  const bool mark = id == H_SET_IN || id == H_SET_OUT;
  if (!accent) c.stroke(r, mark ? kCyan : 0xFFFFFF, mark ? (hov ? 0.75f : 0.4f) : hov ? 0.25f : 0.11f, 12);
  float x = r.left + 15;
  if (pic) {
    icon(c, pic, x - 2, r.top + (h - 20) / 2, 20, kText, a);
    x += 28;
  }
  if (id == H_SET_IN) {  // [ in front, ] behind
    for (auto [p, q] : {std::pair<D2D1_POINT_2F, D2D1_POINT_2F>{{x + 6, r.top + h / 2 - 8}, {x, r.top + h / 2 - 8}}, {{x, r.top + h / 2 - 8}, {x, r.top + h / 2 + 8}}, {{x, r.top + h / 2 + 8}, {x + 6, r.top + h / 2 + 8}}}) c.line(p, q, kCyan, 1, 3);
    x += 15;
  }
  c.text(t, {x, r.top, r.right, r.bottom - 1}, 14, accent ? kNight : kText, a, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  if (id == H_SET_OUT) {
    x += c.text_width(t, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 9;
    for (auto [p, q] : {std::pair<D2D1_POINT_2F, D2D1_POINT_2F>{{x, r.top + h / 2 - 8}, {x + 6, r.top + h / 2 - 8}}, {{x + 6, r.top + h / 2 - 8}, {x + 6, r.top + h / 2 + 8}}, {{x + 6, r.top + h / 2 + 8}, {x, r.top + h / 2 + 8}}}) c.line(p, q, kCyan, 1, 3);
  }
  if (key) {
    const float kw = key_w(c, key);
    const D2D1_RECT_F k{r.right - 12 - kw, r.top + (h - 20) / 2, r.right - 12, r.top + (h + 20) / 2};
    c.fill(k, kNight, 0.8f, 5);
    c.stroke(k, 0xFFFFFF, 0.2f, 5);
    c.text(key, k, 12, kSoft, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  if (on) c.hit(r, id, arg);
  return r;
}

// The whole recording as a line, the buttons, and the clip from close by.
void LibraryWindow::paint_deck(Canvas& c, D2D1_RECT_F r, const Entry& e) {
  float y = r.top;
  paint_timeline(c, {r.left, y, r.right, y + kLineH}, e);
  y += kLineH + 8;
  const float mid = y + kRunH / 2;
  const int64_t pos = pos_ms();
  float x = r.left;
  auto round = [&](float size, int id, int arg, const char* pic, bool main) {
    const D2D1_POINT_2F m{x + size / 2, mid};
    const bool hov = hover_id_ == id && hover_arg_ == arg;
    c.circle(m, size / 2, main ? kText : hov ? kPanel2 : kPanel, main ? (hov ? 1.f : 0.93f) : full_ ? 0.92f : 1.f);
    const float s = main ? 24.f : 27.f;
    icon(c, pic, m.x - s / 2, m.y - s / 2, s, main ? kNight : kText, 1, main);
    if (!main) c.text(L"10", {m.x - 12, m.y - 6, m.x + 12, m.y + 10}, 8.5f, kText, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    c.hit({m.x - size / 2, m.y - size / 2, m.x + size / 2, m.y + size / 2}, id, arg);
    x += size + 8;
  };
  round(40, H_STEP, -10, kIconBack, false);
  round(44, H_PLAY, 0, player_.is_open() && player_.playing() ? kIconPause : kIconPlay, true);
  round(40, H_STEP, 10, kIconOn, false);
  const std::wstring now = w(format_duration(clip_.preview ? std::max<int64_t>(0, pos - clip_.edit.in()) : pos));
  const std::wstring all = L" / " + w(format_duration(clip_.preview ? clip_.edit.out() - clip_.edit.in() : e.s.duration_ms()));
  x += 6;
  const float nw = c.text_width(now, 16, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  c.text(now, {x, y, x + nw + 4, y + kRunH}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  c.text(all, {x + nw + 2, y, x + nw + 90, y + kRunH}, 14, kSoft);
  // The clock changes its width all the time; what stands next to it doesn't move.
  x += c.text_width(L"0:00:00 / 0:00:00", 15, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 10;

  const D2D1_RECT_F row{0, mid - 20, 0, mid + 20};
  float xr = r.right;
  auto right = [&](const std::wstring& t, int id, const char* pic, const wchar_t* key, bool accent = false) {
    const float bw = button_w(c, t, pic != nullptr, key);
    deck_button(c, {xr - bw, row.top, xr, row.bottom}, t, id, 0, pic, key, accent);
    xr -= bw + 8;
  };
  right(full_ ? L"Exit" : L"Full screen", H_FULL, full_ ? kIconSmall : kIconFull, full_ ? L"Esc" : L"F");
  if (full_ && clip_.on && !crew_clip()) right(L"Sound", H_SOUND, kIconSpeaker, nullptr);
  if (!clip_.on) {
    if (e.s.state != SessionState::Recording) right(L"\u2702  Make a clip", H_CLIP_MODE, nullptr, nullptr);
    return;
  }
  const float iw = button_w(c, L"Set in", false, L"I") + 15, ow = button_w(c, L"Set out", false, L"O") + 15;
  deck_button(c, {x, row.top, x + iw, row.bottom}, L"Set in", H_SET_IN, 0, nullptr, L"I");
  x += iw + 8;
  if (x + ow < xr) deck_button(c, {x, row.top, x + ow, row.bottom}, L"Set out", H_SET_OUT, 0, nullptr, L"O");
  y += kRunH + 10;

  paint_strip(c, {r.left + 16, y, r.right - 16, y + kStripH});
  y += kStripH + wave_height() + 4 + kRulerH + 8;
  if (const float ph = part_height(); ph > 0) {
    paint_part(c, {r.left, y, r.right, y + ph - 8});
    y += ph;
  }

  // What it's made of, and what to do with it.
  const auto& ed = clip_.edit;
  const float ty = y + kActsH / 2;
  float bx = r.right;
  auto act = [&](const std::wstring& t, int id, bool accent, bool on = true) {
    const float bw = button_w(c, t);
    deck_button(c, {bx - bw, ty - 20, bx, ty + 20}, t, id, 0, nullptr, nullptr, accent, on);
    bx -= bw + 8;
  };
  act(L"Save clip", H_CLIP_SAVE, true);
  act(clip_.preview ? L"Stop preview" : L"Preview clip", H_CLIP_PREVIEW, false);
  act(L"Undo", H_UNDO, false, ed.can_undo());
  if (crew_clip() && clip_.sel > 0 && clip_.sel >= (int)ed.parts().size()) clip_.sel = -1;
  const bool chips = crew_clip() && clip_.sel >= 0;
  if (chips && r.right - r.left < 1100) return paint_chips(c, {r.left, y, bx - 8, y + kActsH});  // no room for both
  float tx = r.left;
  auto say = [&](const std::wstring& t, bool strong) {
    const auto wt = strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    const float tw = c.text_width(t, 14.5f, wt);
    if (tx + tw < bx) c.text(t, {tx, y, tx + tw + 3, y + kActsH}, 14.5f, strong ? kText : kSoft, 1, wt);
    tx += tw + 5;
  };
  say(L"Clip", false);
  say(tenths(ed.in()), true);
  say(L"to", false);
  say(tenths(ed.out()) + L",", true);
  say(tenths(ed.out() - ed.in()), true);
  say(L"long", false);
  if (chips) paint_chips(c, {tx + 22, y, bx - 8, y + kActsH});
}

void LibraryWindow::paint_strip(Canvas& c, D2D1_RECT_F r) {
  clip_.strip = r;
  const double span = (double)std::max<int64_t>(1, clip_.to - clip_.from);
  auto xat = [&](int64_t t) { return r.left + (r.right - r.left) * (float)std::clamp((t - clip_.from) / span, 0.0, 1.0); };
  c.fill(r, kWell, 1, 8);
  c.push_clip(r);
  const int n = crew_clip() ? 0 : std::max(4, (int)std::lround((r.right - r.left) / ((r.bottom - r.top) * 16 / 9)));
  const float pw = (r.right - r.left) / (float)std::max(1, n);
  if (crew_clip()) paint_blocks(c, r);
  for (int i = 0; i < n; ++i) {
    const int64_t t = clip_.from + (int64_t)(span * (i + 0.5) / n);
    const D2D1_RECT_F p{r.left + pw * i, r.top, r.left + pw * (i + 1) + 0.5f, r.bottom};
    const Source src = source_of(angle_id_, t);
    if (const auto pic = frames_.at(src.file, t - src.start_ms)) c.pixels(pic->id, pic->w, pic->h, pic->bgra.data(), p);
    else if (const Entry* e = match(); !clip_.demo || !e || !c.picture(thumb_of(e->folder, e->s), p)) c.fill({p.left + 1, p.top, p.right - 1, p.bottom}, kPanel2, 0.6f);
  }
  const float a = xat(clip_.edit.in()), b = xat(clip_.edit.out());
  c.fill({r.left, r.top, a, r.bottom}, kNight, 0.77f);
  c.fill({b, r.top, r.right, r.bottom}, kNight, 0.77f);
  c.pop_clip();
  if (!crew_clip()) c.hit({r.left, r.top - 4, r.right, r.bottom + 4}, H_STRIP);  // the parts have their own
  // The clip: a frame with a grip on both ends.
  c.fill({a, r.top - 3, b, r.top}, kCyan);
  c.fill({a, r.bottom, b, r.bottom + 3}, kCyan);
  for (int i = 0; i < 2; ++i) {
    const D2D1_RECT_F g = i ? D2D1_RECT_F{b, r.top - 3, b + 15, r.bottom + 3} : D2D1_RECT_F{a - 15, r.top - 3, a, r.bottom + 3};
    const bool hot = hover_id_ == (i ? H_CLIP_OUT : H_CLIP_IN) || drag_ == (i ? D_OUT : D_IN);
    c.fill(g, hot ? 0x8BEBFA : kCyan, 1, 6);
    c.fill(i ? D2D1_RECT_F{g.left, g.top, g.left + 6, g.bottom} : D2D1_RECT_F{g.right - 6, g.top, g.right, g.bottom}, hot ? 0x8BEBFA : kCyan);
    const float m = (g.left + g.right) / 2, my = (g.top + g.bottom) / 2;
    c.fill({m - 1, my - 10, m + 1, my + 10}, kNight, 1, 1);
    c.hit({g.left - (i ? 0 : 8), g.top - 6, g.right + (i ? 8 : 0), g.bottom + 6}, i ? H_CLIP_OUT : H_CLIP_IN);
  }
  const float wave = wave_height();
  if (wave > 0) paint_waves(c, {r.left, r.bottom + 6, r.right, r.bottom + 2 + wave});
  if (const int64_t pos = pos_ms(); pos >= clip_.from && pos <= clip_.to) {
    const float x = xat(pos), low = r.bottom + (wave > 0 ? wave + 3 : 9);
    c.fill({x - 2.5f, r.top - 9, x + 2.5f, low}, 0x000000, 0.5f, 2);
    c.fill({x - 1.5f, r.top - 9, x + 1.5f, low}, 0xFFFFFF, 1, 1.5f);
    c.circle({x, r.top - 9}, 5.5f, 0xFFFFFF);
  }
  // The time below it, at round moments.
  int64_t step = 600'000;
  for (int64_t s : {1, 2, 5, 10, 15, 30, 60, 120, 300})
    if (s * 1000 / span * (r.right - r.left) > 74) { step = s * 1000; break; }
  for (int64_t t = (clip_.from + step - 1) / step * step; t <= clip_.to; t += step) {
    const float x = xat(t);
    if (x < r.left + 14 || x > r.right - 14) continue;
    c.text(w(format_duration(t)), {x - 40, r.bottom + 4 + wave, x + 40, r.bottom + 4 + wave + kRulerH}, 12, kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
  }
}

// One slider for each sound. The full mix isn't one of them: it's what you get with all of them up.
void LibraryWindow::paint_mixer(Canvas& c, D2D1_RECT_F r) {
  const auto tracks = sound_tracks();
  const auto lv = clip_.sound ? clip_.sound->levels() : std::vector<float>{};
  const int part = part_now();
  const ClipMix& m = clip_.edit.mix(part);
  c.fill(r, kPanel, full_ ? 0.96f : 1.f, 12);
  const float x0 = r.left + 14, x1 = r.right - 14;
  float y = r.top + 12;
  c.text(L"Sound", {x0, y, x1, y + 24}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  if (!(m == ClipMix{})) {
    const D2D1_RECT_F b{x1 - 58, y - 1, x1, y + 25};
    const bool hov = hover_id_ == H_MIX_RESET;
    c.stroke(b, 0xFFFFFF, hov ? 0.3f : 0.13f, 13);
    c.text(L"Reset", b, 13, hov ? kText : kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    c.hit(b, H_MIX_RESET);
  }
  y += 32;

  // How the picture fits, if the screen isn't shaped like a normal video.
  float bottom = r.bottom - 12;
  const auto [sw, sh] = picture_size();
  if (own_shape(sw, sh)) {
    const float h = 54;
    if (bottom - h - 8 - y > 120) {
      paint_piece(c, {x0, bottom - h, x1, bottom}, sw, sh);
      bottom -= h + 10;
      c.line({x0, bottom + 4}, {x1, bottom + 4}, 0xFFFFFF, 0.08f);
    }
  }
  const bool twice = m.discord_twice() && std::any_of(tracks.begin(), tracks.end(), [](auto& t) { return t.kind == ClipSound::Discord; });
  const std::wstring tip = twice ? L"Discord plays twice now, because it\u2019s in Rest of system too. Turn one of them down."
                                 : L"You hear every change while it plays. The clip is saved the way it sounds.";
  const float tip_h = std::min(52.f, c.para_height(tip, x1 - x0, 12.5f) + 2);
  if (bottom - tip_h - 8 - y > 100 || twice) {
    c.para(tip, {x0, bottom - tip_h, x1, bottom}, 12.5f, twice ? kWarn : kSoft);
    bottom -= tip_h + 8;
  }
  clip_.fader = {};
  const int n = std::max(1, (int)tracks.size());
  clip_.upright = bottom - y >= 172;
  for (int i = 0; i < (int)tracks.size(); ++i) {
    const auto k = (size_t)tracks[(size_t)i].kind;
    const float v = m.volume[k], loud = m.loud(tracks[(size_t)i].kind);
    const bool off = loud <= 0;
    const size_t t = (size_t)tracks[(size_t)i].track;
    const float level = loudness(lv, (int)t);
    const std::wstring name = w(sound_name(tracks[(size_t)i].kind)), pct = m.muted[k] ? L"Muted" : std::format(L"{}%", (int)std::lround(v * 100));
    const UINT32 ink = off ? 0x8F8AB0 : kText;
    auto mute = [&](float mx, float my) {
      const D2D1_RECT_F b{mx - 18, my - 15, mx + 18, my + 15};
      if (hover_id_ == H_MUTE && hover_arg_ == (int)k) c.fill(b, 0xFFFFFF, 0.09f, 8);
      icon(c, kIconSpeaker, mx - 10, my - 10, 20, ink);
      icon(c, off ? kIconSilent : kIconSound, mx - 10, my - 10, 20, ink);
      c.hit(b, H_MUTE, (int)k);
    };
    const bool held = drag_ == D_FADER && clip_.held == (int)k;
    if (clip_.upright) {
      const float gap = 6, cw = std::min(110.f, (x1 - x0 - gap * (float)(n - 1)) / (float)n), left = x0 + ((x1 - x0) - cw * (float)n - gap * (float)(n - 1)) / 2 + (cw + gap) * (float)i;
      const D2D1_RECT_F card{left, y, left + cw, bottom};
      c.fill(card, kPanel2, 1, 10);
      const float cx = left + cw / 2;
      if (name == L"Rest of system" && cw < 104) {
        c.text(L"Rest of", {left, y + 6, left + cw, y + 22}, 12.5f, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
        c.text(L"system", {left, y + 21, left + cw, y + 37}, 12.5f, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      } else {
        c.text(name, {left, y + 6, left + cw, y + 37}, 12.5f, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      }
      const D2D1_RECT_F f{left + 4, y + 44, left + cw - 4, bottom - 62};
      clip_.fader[k] = f;
      c.fill({cx - 4, f.top, cx + 4, f.bottom}, kWell, 1, 4);
      meter(c, {cx - 4, f.bottom - (f.bottom - f.top) * level, cx + 4, f.bottom}, {cx, f.bottom}, {cx, f.top});
      const float cy = f.top + 10 + (1 - v) * (f.bottom - f.top - 20);
      const D2D1_RECT_F cap{cx - 19, cy - 10, cx + 19, cy + 10};
      c.fill({cap.left, cap.top + 3, cap.right, cap.bottom + 3}, 0x000000, 0.4f, 6);
      c.fill(cap, held || (hover_id_ == H_FADER && hover_arg_ == (int)k) ? 0xFFFFFF : 0xDDD9F0, 1, 6);
      c.fill({cap.left + 8, cy - 1, cap.right - 8, cy + 1}, 0x4A4372, 1, 1);
      c.hit(f, H_FADER, (int)k);
      c.text(pct, {left, bottom - 60, left + cw, bottom - 38}, 13.5f, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      mute(cx, bottom - 20);
    } else {
      const float rh = std::clamp((bottom - y) / (float)n, 24.f, 52.f), ry = y + rh * (float)i;
      const bool two = rh >= 42;
      mute(x0 + 16, ry + rh / 2);
      const float fx = two ? x0 + 38 : x0 + 38 + 96, fy = two ? ry + rh - 15 : ry + rh / 2;
      c.text(name, {x0 + 38, two ? ry : ry, two ? x1 - 50 : fx - 4, two ? ry + rh - 22 : ry + rh}, 13, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      c.text(pct, {x1 - 50, ry, x1, two ? ry + rh - 22 : ry + rh}, 13, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
      const D2D1_RECT_F f{fx, fy - 11, two ? x1 : x1 - 54, fy + 11};
      clip_.fader[k] = f;
      c.fill({f.left, fy - 4, f.right, fy + 4}, kWell, 1, 4);
      meter(c, {f.left, fy - 4, f.left + (f.right - f.left) * level, fy + 4}, {f.left, fy}, {f.right, fy});
      const float px = f.left + 9 + v * (f.right - f.left - 18);
      c.fill({px - 9, fy - 11, px + 9, fy + 11}, held || (hover_id_ == H_FADER && hover_arg_ == (int)k) ? 0xFFFFFF : 0xDDD9F0, 1, 6);
      c.fill({px - 1, fy - 5, px + 1, fy + 5}, 0x4A4372, 1, 1);
      c.hit(f, H_FADER, (int)k);
    }
  }
}

// A super wide (or tall) screen: which piece of it is in the clip, or all of it.
void LibraryWindow::paint_piece(Canvas& c, D2D1_RECT_F r, int sw, int sh) {
  const ClipPart& p = clip_.edit.parts()[(size_t)held_part()];
  const float h = r.bottom - r.top, pw = std::min(h * (float)sw / (float)sh, (r.right - r.left) * 0.55f), ph = pw * (float)sh / (float)sw;
  const D2D1_RECT_F pic{r.left, r.top + (h - ph) / 2, r.left + pw, r.top + (h + ph) / 2};
  clip_.piece = pic;
  c.fill(pic, kWell, 1, 5);
  const int64_t t = pos_ms();
  const Source src = source_of(angle_id_, t);
  const D2D1_RECT_F all = piece_of(angle_id_, t, 0.5f, true);
  if (const auto f = frames_.at(src.file, t - src.start_ms)) c.pixels(f->id, f->w, f->h, f->bgra.data(), pic, 5, 1, &all);
  else if (demo_here_) paint_tile(c, pic, angle_id_);
  if (!p.whole) {
    const CropRect k = crop_to_fill(sw, sh, 16.0 / 9, p.pan);
    const float s = pw / (float)sw;
    const D2D1_RECT_F q{pic.left + k.x * s, pic.top + k.y * s, pic.left + (k.x + k.w) * s, pic.top + (k.y + k.h) * s};
    c.fill({pic.left, pic.top, q.left, pic.bottom}, kNight, 0.65f);
    c.fill({q.right, pic.top, pic.right, pic.bottom}, kNight, 0.65f);
    c.stroke(q, kCyan, 1, 4, 2);
    if (k.w < sw) c.hit(pic, H_PIECE);
  }
  float y = r.top;
  const float bh = (h - 6) / 2;
  for (int i = 0; i < 2; ++i) {
    const D2D1_RECT_F b{pic.right + 12, y, r.right, y + bh};
    const bool on = p.whole == (i == 1), hov = hover_id_ == H_WHOLE && hover_arg_ == i;
    c.fill(b, on ? 0x17364A : hov ? kPanel2 : kPanel, 1, 7);
    c.stroke(b, on ? kCyan : 0xFFFFFF, on ? 0.9f : 0.12f, 7);
    c.text(i ? L"Show everything" : L"Fill the frame", b, 12.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    c.hit(b, H_WHOLE, i);
    y += bh + 6;
  }
}

// ---------------------------------------------------------------- full screen

void LibraryWindow::go_full(bool on) {
  if (on == full_ || page_ != Page::Match) return;
  full_ = on;
  if (on) {
    if (!player_.is_open()) {
      int64_t at = clip_.on ? clip_.edit.in() : 0;
      if (open_at(&at, true)) player_.show(at);
    }
    GetWindowPlacement(hwnd_, &before_full_);
    style_before_ = GetWindowLongPtrW(hwnd_, GWL_STYLE);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
    SetWindowLongPtrW(hwnd_, GWL_STYLE, style_before_ & ~(LONG_PTR)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
    SetWindowPos(hwnd_, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    static const bool known = [&] {
      WNDCLASSW wc{};
      wc.lpfnWndProc = bar_proc;
      wc.hInstance = inst_;
      wc.lpszClassName = L"LobbyTapesBar";
      return RegisterClassW(&wc) != 0;
    }();
    (void)known;
    for (HWND* b : {&bar_, &side_})
      if (!*b) *b = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"LobbyTapesBar", L"", WS_POPUP, 0, 0, 10, 10, hwnd_, nullptr, inst_, this);
    bar_a_ = 0;
    GetCursorPos(&cursor_);
    wake();
    SetTimer(hwnd_, TIMER_BAR, 33, nullptr);
  } else {
    KillTimer(hwnd_, TIMER_BAR);
    for (HWND b : {bar_, side_}) if (b) ShowWindow(b, SW_HIDE);
    clip_.mixer_open = false;
    bar_a_ = 0;
    SetWindowLongPtrW(hwnd_, GWL_STYLE, style_before_);
    SetWindowPlacement(hwnd_, &before_full_);
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
  }
  hover_id_ = 0;
  tracking_ = false;
  set_pace();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::wake() { woke_ = GetTickCount64(); }

void LibraryWindow::bar_tick() {
  if (!full_ || !bar_) return;
  // Only a mouse that really moved counts: Windows also reports it when something moves under it.
  POINT p;
  RECT all;
  GetCursorPos(&p);
  GetWindowRect(hwnd_, &all);
  if (std::abs(p.x - cursor_.x) > 1 || std::abs(p.y - cursor_.y) > 1) {
    cursor_ = p;
    if (PtInRect(&all, p)) wake();  // not when you're busy on another screen
  }
  const bool gone = save_.open || IsIconic(hwnd_);
  const bool show = !gone && (drag_ || GetTickCount64() - woke_ < kQuietMs);
  const float was = bar_a_;
  bar_a_ = gone ? 0 : std::clamp(bar_a_ + (show ? 0.25f : -0.12f), 0.f, 1.f);
  if (bar_a_ <= 0) {
    if (was > 0 || IsWindowVisible(bar_)) {
      for (HWND b : {bar_, side_}) if (b) ShowWindow(b, SW_HIDE);
      place_cams();
      tracking_ = false;
      hover_id_ = 0;
      if (!gone) SetCursor(nullptr);
    }
    return;
  }
  paint_bar();
}

void LibraryWindow::paint_bar() {
  const Entry* e = match();
  if (!e || !bar_) return;
  RECT rc;
  GetClientRect(hwnd_, &rc);
  POINT o{0, 0};
  ClientToScreen(hwnd_, &o);
  const float s = (float)GetDpiForWindow(hwnd_) / 96.f, W = (float)rc.right / s, H = (float)rc.bottom / s;
  const float deck = deck_height(), mixer = clip_.on && clip_.mixer_open && !crew_clip() ? 312.f : 0.f, fade = 70, tall = std::min(H, fade + mixer + deck + 26);
  const int w = rc.right, h = (int)std::lround(tall * s);
  if (w < 50 || h < 50) return;
  const HBITMAP bmp = render_dib(w, h, [&](ID2D1RenderTarget* rt) {
    rt->SetDpi(96.f * s, 96.f * s);
    bar_cv_.begin_on(rt, W, tall);
    shade(bar_cv_, mixer, W, tall);
    const float side = std::clamp(W * 0.03f, 24.f, 70.f);
    if (mixer > 0) paint_mixer(bar_cv_, {W - side - 420, 10, W - side, mixer});
    paint_deck(bar_cv_, {side, tall - 26 - deck, W - side, tall - 26}, *e);
    if (!toast_.empty()) {
      const float tw = bar_cv_.text_width(toast_, 14) + 36;
      const D2D1_RECT_F r{(W - tw) / 2, mixer + 8, (W + tw) / 2, mixer + 46};
      bar_cv_.fill(r, kPanel2, 0.97f, 19);
      bar_cv_.stroke(r, kCyan, 0.5f, 19);
      bar_cv_.text(toast_, r, 14, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    bar_cv_.end_on();
    bar_cv_.forget();
  });
  present_layered(bar_, bmp, o.x, o.y + rc.bottom - h, w, h, (BYTE)std::lround(bar_a_ * 255));
  DeleteObject(bmp);
  if (!IsWindowVisible(bar_)) ShowWindow(bar_, SW_SHOWNOACTIVATE);
  paint_side();
}

LRESULT CALLBACK LibraryWindow::bar_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
  auto* self = reinterpret_cast<LibraryWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("full screen", [&]() -> LRESULT {
    const float x = self->dip((short)LOWORD(lp)), y = self->dip((short)HIWORD(lp));
    Canvas& cv = h == self->side_ ? self->side_cv_ : self->bar_cv_;
    switch (m) {
      case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
      case WM_LBUTTONDOWN: self->wake(); self->press(h, cv, x, y); return 0;
      case WM_MOUSEMOVE: self->moved(h, cv, x, y); return 0;
      case WM_LBUTTONUP: self->wake(); self->release(cv, x, y); return 0;
      case WM_CAPTURECHANGED: return 0;
      case WM_MOUSELEAVE:
        self->tracking_ = false;
        self->hover_id_ = self->hover_arg_ = 0;
        return 0;
      case WM_SETCURSOR: SetCursor(cursor_for(self->hover_id_)); return TRUE;
      case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, wp, lp);
  }, LRESULT{0});
}

void LibraryWindow::paint_full(const Entry& e) {
  const float W = cv_.width(), H = cv_.height();
  cv_.fill({0, 0, W, H}, 0x000000);
  video_ = {0, 0, W, H};
  if (!player_.is_open()) {
    const float vh = std::min(H, W * 9 / 16), vw = vh * 16 / 9;
    const D2D1_RECT_F pic{(W - vw) / 2, (H - vh) / 2, (W + vw) / 2, (H + vh) / 2};
    if (demo_here_ && multicam_) paint_tile(cv_, pic, angle_id_);
    else cv_.picture(thumb_of(e.folder, e.s), pic, 0, 0.9f);
    cv_.hit(video_, H_PLAY);
  }
  if (!full_demo_ || save_.open) return;
  // A test picture: what the window over the video would show.
  const float deck = deck_height(), mixer = clip_.on && clip_.mixer_open && !crew_clip() ? 312.f : 0.f, top = H - deck - 26 - 70;
  shade(cv_, top, W, H);
  if (mixer > 0) paint_mixer(cv_, {W - 40 - 420, top - mixer + 10, W - 40, top});
  if (crew_clip()) paint_views(cv_, side_panel(), false, true);
  paint_deck(cv_, {40, H - 26 - deck, W - 40, H - 26}, e);
}

void LibraryWindow::show_clip_editor(bool full, bool sound) {
  if (!clip_.on) start_clip_mode();
  clip_.demo = true;
  scrub_ = clip_.edit.in() + (clip_.edit.out() - clip_.edit.in()) * 2 / 5;
  full_demo_ = full_ = full;
  clip_.mixer_open = sound;
  tab_ = 1;
  hover_id_ = 0;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

}  // namespace gl::ui
