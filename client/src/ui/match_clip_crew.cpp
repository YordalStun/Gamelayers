// A clip out of everyone's views: click on a friend, and from there on the clip shows what they saw, with
// their sound. Each part has its own mix. See match_clip.cpp for the rest of the clip editor.
#include "ui/library.h"
#include "ui/library_parts.h"
#include <algorithm>
#include <cmath>
#include <format>
#include "gl/log.h"
#include "gl/util.h"
#include "../muxer.h"

namespace gl::ui {

namespace {
constexpr float kName = 24;  // the row below a picture: videos are windows of their own and hide what's drawn on them

std::wstring shape_name(int w, int h) {
  const double a = h > 0 ? (double)w / h : 0;
  constexpr std::pair<double, const wchar_t*> known[] = {{16.0 / 9, L""}, {16.0 / 10, L"16:10"}, {4.0 / 3, L"4:3"}, {5.0 / 4, L"5:4"}, {3.0 / 2, L"3:2"}, {64.0 / 27, L"21:9"}, {43.0 / 18, L"21:9"}, {32.0 / 9, L"32:9"}, {9.0 / 16, L"9:16"}};
  for (auto& [k, n] : known) if (std::abs(a - k) < 0.02 * k) return n;
  return std::format(L"{}\u00d7{}", w, h);
}
}  // namespace

bool own_shape(int w, int h) { return h > 0 && std::abs((double)w / h - 16.0 / 9) > 0.03; }

// ---------------------------------------------------------------- whose view

std::vector<LibraryWindow::Face> LibraryWindow::faces() const {
  std::vector<Face> out{{"", L"You", kCyan, "", -1}};
  const auto ms = mates();
  for (int i = 0; i < (int)ms.size(); ++i) {
    const Mate& m = ms[(size_t)i];
    if (m.copy >= 0 || m.full >= 0) out.push_back({m.owner, m.name, m.color, view_for(m.owner), i});
  }
  return out;
}

std::string LibraryWindow::view_for(const std::string& who) const {
  if (who.empty() || owner_of(angle_id_) == who) return who.empty() ? std::string() : angle_id_;
  for (auto& c : cams_) if (owner_of(c.id) == who) return c.id;
  for (auto& m : mates()) if (m.owner == who) return view_of(m, false);
  return {};
}

bool LibraryWindow::films(const std::string& view, int64_t t) const {
  if (demo_here_) return true;
  const Source s = source_of(view, t);
  return !s.file.empty() && t >= s.start_ms && t <= s.start_ms + s.length_ms;
}

std::string LibraryWindow::view_in_clip(int part, int64_t t) const {
  const auto& parts = clip_.edit.parts();
  if (part < 0 || part >= (int)parts.size() || parts[(size_t)part].who.empty()) return {};
  const std::string v = view_for(parts[(size_t)part].who);
  return !v.empty() && films(v, t) ? v : std::string();
}

// Two videos are never exactly at the same moment. Just after a cut, the new one may still be a little before it.
int LibraryWindow::part_now() const {
  const int64_t t = pos_ms();
  const auto& parts = clip_.edit.parts();
  const int at = clip_.edit.part_at(t);
  if (!crew_clip() || scrub_ >= 0 || at != clip_.shown - 1 || clip_.shown >= (int)parts.size()) return at;
  return parts[(size_t)clip_.shown].at_ms - t <= (player_.playing() ? 600 : 120) ? clip_.shown : at;
}

// ---------------------------------------------------------------- cutting

// They trade places: the small one is already playing, so there's no wait.
bool LibraryWindow::trade(const std::string& view) {
  for (auto& c : cams_) {
    if (owner_of(c.id) != owner_of(view) || !c.p || !c.p->is_open()) continue;
    c.p->rate(1);
    player_.swap(*c.p);
    std::swap(c.id, angle_id_);
    audio_ = angle_id_.empty() ? player_.audio_track() : 0;
    c.jump = false;
    return true;
  }
  return false;
}

void LibraryWindow::follow_cuts() {
  if (!crew_clip() || demo_here_ || scrub_ >= 0 || !player_.is_open()) return;
  const int64_t t = pos_ms();
  const int p = part_now();
  clip_.shown = p;
  const std::string id = view_in_clip(p, t);
  if (owner_of(id) == owner_of(angle_id_)) return;
  const bool on = player_.wants_play();
  if (trade(id) && std::llabs(pos_ms() - t) < 250) {
    if (on != player_.playing()) on ? player_.play() : player_.pause();
  } else {
    angle_id_ = id;
    int64_t at = t;
    if (open_at(&at, true)) {
      if (on) player_.seek(at), player_.play();
      else player_.show(at);
    }
  }
  place_player();
  place_cams();
  hear();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::cut_to(const std::string& who) {
  const auto all = faces();
  const auto f = std::find_if(all.begin(), all.end(), [&](auto& x) { return x.who == who; });
  if (f == all.end()) return;
  const int64_t t = pos_ms();
  if (!who.empty() && f->view.empty()) return toast(f->name + L"\u2019s view isn\u2019t here yet.");
  if (!films(f->view, t)) return toast(f->name + L" wasn\u2019t recording at that moment.");
  if (!clip_.edit.cut(t, who)) return toast(who.empty() ? L"You\u2019re already on here." : f->name + L" is already on here.");
  const auto& parts = clip_.edit.parts();
  const int part = clip_.edit.part_at(t);
  // The same piece of their screen as in their other parts. Only the sound starts afresh.
  for (int i = 0; i < (int)parts.size(); ++i)
    if (i != part && parts[(size_t)i].who == who) { clip_.edit.set_view(part, parts[(size_t)i].pan, parts[(size_t)i].whole); break; }
  clip_.sel = -1;
  clip_.shown = part;
  if (demo_here_) angle_id_ = f->view;
  follow_cuts();
  toast((who.empty() ? std::wstring(L"Your view") : f->name) + L" from " + tenths(t));
}

void LibraryWindow::crew_mode(bool on) {
  if (on == multicam_) return;
  const int64_t t = pos_ms();
  const bool playing = player_.is_open() && player_.wants_play();
  clip_.sel = -1;
  if (on) {
    for (int i = 0; i < (int)clip_.edit.parts().size(); ++i) clip_.edit.set_view(i, clip_.edit.parts()[(size_t)i].pan, false);
    clip_.shown = clip_.edit.part_at(t);
    return start_multicam();
  }
  clip_.edit.one_view("");  // Undo brings everyone back
  clip_.shown = 0;
  stop_multicam();
  if (!angle_id_.empty()) {
    angle_id_.clear();
    int64_t at = t;
    if (open_at(&at, true)) {
      if (playing) player_.seek(at), player_.play();
      else player_.show(at);
    }
  }
  const auto [w, h] = picture_size();
  clip_.edit.set_view(0, 0.5f, !is_wide(w, h));
  hear();
}

bool LibraryWindow::crew_click(int id, int arg) {
  if (id == H_MULTICAM) return crew_mode(!multicam_), true;
  if (!crew_clip()) return false;
  const auto& parts = clip_.edit.parts();
  switch (id) {
    case H_CUT_TO: {
      const auto all = faces();
      if (arg >= 0 && arg < (int)all.size()) cut_to(all[(size_t)arg].who);
      return true;
    }
    case H_PART_WHO: {
      const auto all = faces();
      if (clip_.sel < 0 || clip_.sel >= (int)parts.size() || arg < 0 || arg >= (int)all.size()) return true;
      const Face& f = all[(size_t)arg];
      const int64_t from = parts[(size_t)clip_.sel].at_ms;
      if (!f.who.empty() && f.view.empty()) return toast(f.name + L"\u2019s view isn\u2019t here yet."), true;
      if (!films(f.view, std::max(from, clip_.edit.in()))) return toast(f.name + L" wasn\u2019t recording at that moment."), true;
      clip_.edit.change_part(clip_.sel, f.who);
      clip_.sel = clip_.edit.part_at(from);
      clip_.shown = clip_.edit.part_at(pos_ms());
      return true;
    }
    case H_CUT_REMOVE: {
      const int part = clip_.sel >= 0 ? clip_.sel : part_now();
      if (part <= 0) return toast(L"The clip starts with this one. Click on somebody else to change it."), true;
      clip_.edit.remove_cut(part);
      clip_.sel = -1;
      clip_.shown = clip_.edit.part_at(pos_ms());
      return true;
    }
    case H_MIX_SPREAD: {
      const int part = part_now();
      clip_.edit.spread_mix(part);
      for (auto& f : faces()) if (f.who == parts[(size_t)part].who) toast(f.who.empty() ? L"All your parts sound like this now" : L"All of " + f.name + L"\u2019s parts sound like this now");
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------- how it fits the frame

const LibraryWindow::ViewInfo& LibraryWindow::info_of(const fs::path& file) const {
  auto [it, fresh] = infos_.try_emplace(file);
  if (fresh)
    if (const auto m = probe(file)) {
      std::error_code ec;
      const auto size = fs::file_size(file, ec);
      it->second = {m->width, m->height, m->fps, !ec && m->duration_ms > 0 ? (int)(size * 8 / (uint64_t)m->duration_ms) : 0, spans_from_text(m->comment)};
    }
  return it->second;
}

LibraryWindow::Frame LibraryWindow::frame_of(const std::string& view, int64_t t) const {
  auto whole = [](int w, int h) { return Frame{w, h, {0, 0, w, h}}; };
  if (const auto d = demo_shapes_.find(owner_of(view)); d != demo_shapes_.end()) return whole(d->second.first, d->second.second);
  const Entry* e = match();
  if (view.empty() && e) {
    const MediaFile* f = nullptr;
    for (auto& x : e->s.files) if (t >= x.start_ms || !f) f = &x;
    if (f && f->width > 0 && f->height > 0) return whole(f->width, f->height);
  }
  if (const Source s = source_of(view, t); !demo_here_ && !s.file.empty())
    if (const ViewInfo& i = info_of(s.file); i.w > 0 && i.h > 0) return {i.w, i.h, picture_at(i.spans, t - s.start_ms, i.w, i.h)};
  return {};
}

D2D1_RECT_F LibraryWindow::piece_of(const std::string& view, int64_t t, float pan, bool whole) const {
  const Frame f = frame_of(view, t);
  const CropRect k = whole ? CropRect{0, 0, f.in.w, f.in.h} : crop_to_fill(f.in.w, f.in.h, 16.0 / 9, pan);
  const float w = (float)f.w, h = (float)f.h;
  return {(float)(f.in.x + k.x) / w, (float)(f.in.y + k.y) / h, (float)(f.in.x + k.x + k.w) / w, (float)(f.in.y + k.y + k.h) / h};
}

// ---------------------------------------------------------------- everyone's view

// As many next to each other as makes them biggest.
Tiles fit_tiles(int n, float W, float H, float gap, float below) {
  Tiles out;
  for (int c = 1; c <= n; ++c) {
    const int rows = (n + c - 1) / c;
    const float by_w = (W - gap * (float)(c - 1)) / (float)c, by_h = ((H - gap * (float)(rows - 1)) / (float)rows - below) * 16 / 9;
    if (const float t = std::min(by_w, by_h); t > out.w) out = {c, rows, t};
  }
  out.w = std::max(out.w, 60.f);
  return out;
}

void LibraryWindow::paint_views(Canvas& c, D2D1_RECT_F r, bool grid, bool over) {
  const auto all = faces();
  const int64_t t = pos_ms();
  const float in = grid ? 0.f : 14.f;
  if (!grid) c.fill(r, kPanel, over ? 0.94f : 1.f, 12);
  float x = r.right - in;
  const float y = r.top + (grid ? 0.f : 11.f);
  if (!over) {
    const std::wstring b = grid ? L"One big" : L"All the same";
    const float bw = c.text_width(b, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 22;
    pill({x - bw, y, x, y + 26}, b, H_GRID);
    x -= bw + 8;
  }
  c.text(L"Click to cut", {r.left + in, y, x, y + 26}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  if (grid) c.text(L"The clip goes on with whoever you click on.", {r.left + in + 104, y, x, y + 26}, 13, kSoft);

  const D2D1_RECT_F room{r.left + in, y + 34, r.right - in, r.bottom - (grid ? 0.f : 8.f)};
  const float W = room.right - room.left, H = room.bottom - room.top, gap = grid ? 14.f : 8.f;
  const int n = (int)all.size();
  const Tiles lay = fit_tiles(n, W, H, gap, kName);
  const float tw = lay.w, th = tw * 9 / 16;
  const float left = room.left + (W - (tw * (float)lay.cols + gap * (float)(lay.cols - 1))) / 2;
  const float up = grid ? room.top + std::max(0.f, (H - (float)lay.rows * (th + kName) - gap * (float)(lay.rows - 1)) / 2) : room.top;
  for (auto& cam : cams_) cam.at = {};
  const std::string now = owner_of(angle_id_);
  std::vector<D2D1_RECT_F> holes;
  for (int i = 0; i < n; ++i) {
    const Face& f = all[(size_t)i];
    const int in_row = i / lay.cols == (n - 1) / lay.cols ? (n - 1) % lay.cols + 1 : lay.cols;  // a last row that isn't full stands in the middle
    const float tx = left + ((float)(i % lay.cols) + (float)(lay.cols - in_row) / 2) * (tw + gap), ty = up + (float)(i / lay.cols) * (th + kName + gap);
    const D2D1_RECT_F pic{tx, ty, tx + tw, ty + th};
    const bool active = f.who == now, here = f.who.empty() || !f.view.empty(), hov = hover_id_ == H_CUT_TO && hover_arg_ == i;
    if (!here) {
      const Mate m = mates()[(size_t)f.mate];
      wait_for(c, pic, m.copy >= 0 ? m.copy : m.full);
    } else if (active && !grid && !demo_here_) {
      // It's the big one: here only a still.
      c.fill(pic, 0x000000, 1, 8);
      const Source s = source_of(angle_id_, t);
      const auto k = piece_of(angle_id_, t, clip_.edit.parts()[(size_t)part_now()].pan, false);
      if (const auto still = frames_.at(s.file, t - s.start_ms)) c.pixels(still->id, still->w, still->h, still->bgra.data(), pic, 8, 1, &k);
    } else {
      paint_tile(c, pic, f.view);
      if (active) video_ = pic;
      else
        for (auto& cam : cams_)
          if (owner_of(cam.id) == f.who) {
            cam.at = pic;
            if (over && cam.p && cam.p->is_open() && films(cam.id, t)) holes.push_back(pic);
          }
    }
    if (active || hov) c.stroke({pic.left - 2, pic.top - 2, pic.right + 2, pic.bottom + 2}, f.color, active ? 1.f : 0.55f, 9, active ? 3.f : 2.f);

    // The row below it: who, the shape of their screen, and which key.
    const float ny = pic.bottom + 3, nb = pic.bottom + kName;
    float right = pic.right;
    if (active) {
      const std::wstring on = tw > 190 ? L"In the clip" : L"On";
      const float pw = c.text_width(on, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 14;
      c.fill({right - pw, ny + 1, right, nb - 2}, f.color, 1, 9);
      c.text(on, {right - pw, ny + 1, right, nb - 2}, 11.5f, kNight, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      right -= pw + 6;
    } else if (i < 9) {
      const D2D1_RECT_F k{right - 19, ny + 1, right, nb - 2};
      c.fill(k, kNight, 0.8f, 5);
      c.stroke(k, 0xFFFFFF, 0.2f, 5);
      c.text(std::to_wstring(i + 1), k, 11.5f, kSoft, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      right -= 25;
    }
    c.circle({tx + 7, (ny + nb) / 2}, 4, f.color);
    const float nw = c.text_width(f.name, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    c.text(f.name, {tx + 17, ny, std::min(right, tx + 19 + nw), nb}, 13, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (here)
      if (const Frame q = frame_of(f.view, t); own_shape(q.in.w, q.in.h) && tx + 24 + nw + 34 < right)
        c.text(shape_name(q.in.w, q.in.h), {tx + 24 + nw, ny, right, nb}, 12, kMuted);
    c.hit({pic.left, pic.top, pic.right, nb}, H_CUT_TO, i);
  }
  // Through these you see (and click on) the videos behind this window.
  for (auto& q : holes) {
    c.rt()->PushAxisAlignedClip(q, D2D1_ANTIALIAS_MODE_ALIASED);
    c.rt()->Clear(D2D1::ColorF(0, 0, 0, 0));
    c.rt()->PopAxisAlignedClip();
  }
  if (!grid && !over && (player_.is_open() || demo_here_))
    for (auto& f : all) if (f.who == now) c.stroke({video_.left - 2, video_.top - 2, video_.right + 2, video_.bottom + 2}, f.color, 0.95f, 10, 3);
}

// ---------------------------------------------------------------- full screen

D2D1_RECT_F LibraryWindow::side_panel() const {
  const float W = cv_.width(), H = cv_.height(), pw = std::clamp(W * 0.17f, 190.f, 320.f);
  const float one = (pw - 28) * 9 / 16 + kName + 8, want = 45 + one * (float)faces().size() + 8;
  return {W - 20 - pw, 20, W - 20, 20 + std::min(want, std::max(140.f, H - deck_height() - 26 - 40 - 20))};
}

void LibraryWindow::paint_side() {
  if (!side_) return;
  if (!crew_clip()) { ShowWindow(side_, SW_HIDE); return; }
  const float s = (float)GetDpiForWindow(hwnd_) / 96.f;
  const D2D1_RECT_F p = side_panel();
  const float W = p.right - p.left, H = p.bottom - p.top;
  const int w = (int)std::lround(W * s), h = (int)std::lround(H * s);
  std::vector<D2D1_RECT_F> before;
  for (auto& c : cams_) before.push_back(c.at);
  const HBITMAP bmp = render_dib(w, h, [&](ID2D1RenderTarget* rt) {
    rt->SetDpi(96.f * s, 96.f * s);
    side_cv_.begin_on(rt, W, H);
    paint_views(side_cv_, {0, 0, W, H}, false, true);
    side_cv_.end_on();
    side_cv_.forget();
  });
  bool moved = !IsWindowVisible(side_);
  for (size_t i = 0; i < cams_.size(); ++i) {
    auto& a = cams_[i].at;
    if (a.right > a.left) a = {a.left + p.left, a.top + p.top, a.right + p.left, a.bottom + p.top};
    moved |= i >= before.size() || memcmp(&a, &before[i], sizeof a) != 0;
  }
  POINT o{(LONG)std::lround(p.left * s), (LONG)std::lround(p.top * s)};
  ClientToScreen(hwnd_, &o);
  present_layered(side_, bmp, o.x, o.y, w, h, (BYTE)std::lround(bar_a_ * 255));
  DeleteObject(bmp);
  if (!IsWindowVisible(side_)) ShowWindow(side_, SW_SHOWNOACTIVATE);
  if (moved) place_cams();
}

// ---------------------------------------------------------------- the strip: who's in the clip when

void LibraryWindow::paint_blocks(Canvas& c, D2D1_RECT_F r) {
  const auto& ed = clip_.edit;
  const auto all = faces();
  const double span = (double)std::max<int64_t>(1, clip_.to - clip_.from);
  auto xat = [&](int64_t t) { return r.left + (r.right - r.left) * (float)std::clamp((double)(t - clip_.from) / span, 0.0, 1.0); };
  const int n = (int)ed.parts().size(), now = part_now();
  for (int i = 0; i < n; ++i) {
    const ClipPart& p = ed.parts()[(size_t)i];
    const int64_t a = i ? p.at_ms : 0, b = i + 1 < n ? ed.parts()[(size_t)i + 1].at_ms : ed.length();
    if (b <= clip_.from || a >= clip_.to) continue;
    UINT32 color = kMuted;
    std::wstring name = L"Not here";
    for (auto& f : all) if (f.who == p.who) color = f.color, name = f.name;
    const float x0 = xat(a), x1 = xat(b);
    const D2D1_RECT_F q{x0 + (i ? 1.f : 0.f), r.top, x1 - 1, r.bottom};
    const bool sel = clip_.sel == i, hov = hover_id_ == H_PART && hover_arg_ == i;
    c.fill(q, color, sel ? 0.5f : i == now ? 0.4f : hov ? 0.36f : 0.28f, 8);
    c.stroke({q.left + 1, q.top + 1, q.right - 1, q.bottom - 1}, sel ? 0xFFFFFF : color, sel ? 0.95f : 0.8f, 7, sel ? 2.f : 1.5f);
    // Where it can be read: inside the piece of it that's in the clip.
    const float t0 = std::max(q.left, xat(ed.in())), t1 = b <= ed.in() || a >= ed.out() ? q.right : std::min(q.right, xat(ed.out()));
    const float room = t1 - (b <= ed.in() || a >= ed.out() ? q.left : t0);
    const float tx = b <= ed.in() || a >= ed.out() ? q.left : t0;
    const bool mixed = !(p.mix == ClipMix{});
    const float nw = c.text_width(name, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const bool both = mixed && room > nw + 48;  // a short part: only the name
    if (both) icon(c, kIconSliders, t1 - 28, (r.top + r.bottom) / 2 - 9, 18, kText, 0.9f);
    if (room > 38) c.text(name, {tx + 12, r.top, t1 - (both ? 32.f : 4.f), r.bottom}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    c.hit({x0, r.top - 4, x1, r.bottom + 4}, H_PART, i);
  }
  for (int i = 1; i < n; ++i) {
    const int64_t a = ed.parts()[(size_t)i].at_ms;
    if (a <= clip_.from || a >= clip_.to) continue;
    const float x = xat(a);
    const bool hot = (hover_id_ == H_CUT && hover_arg_ == i) || (drag_ == D_CUT && clip_.cut == i);
    c.fill({x - (hot ? 3.f : 2.f), r.top + 12, x + (hot ? 3.f : 2.f), r.bottom - 12}, 0xFFFFFF, 1, 2);
    c.hit({x - 7, r.top - 4, x + 7, r.bottom + 4}, H_CUT, i);
  }
}

// What you'd hear, under it: the sound of whoever is on, as loud as their sliders are.
float LibraryWindow::wave_height() const { return crew_clip() && cv_.height() >= 860 ? 34.f : 0.f; }

void LibraryWindow::paint_waves(Canvas& c, D2D1_RECT_F r) {
  const auto& ed = clip_.edit;
  const double span = (double)std::max<int64_t>(1, clip_.to - clip_.from);
  const float w = r.right - r.left, mid = (r.top + r.bottom) / 2, tall = (r.bottom - r.top) / 2;
  const int n = std::max(1, (int)(w / 5));
  const auto all = faces();
  int part = -1;
  std::string id;
  UINT32 color = kMuted;
  std::vector<ClipTrack> tracks;
  Source src;
  c.fill(r, kWell, full_ ? 0.6f : 1.f, 6);
  for (int i = 0; i < n; ++i) {
    const int64_t t = clip_.from + (int64_t)(span * i / n), next = clip_.from + (int64_t)(span * (i + 1) / n);
    if (const int p = ed.part_at(t); p != part) {
      part = p;
      const std::string& who = ed.parts()[(size_t)p].who;
      for (auto& f : all) if (f.who == who) color = f.color;
      id = view_for(who);
      tracks = tracks_of(id);
      src = {};
    }
    if (src.file.empty() || t < src.start_ms || t >= src.start_ms + src.length_ms) src = source_of(id, t);
    const ClipMix& m = ed.parts()[(size_t)part].mix;
    double power = 0;
    if (clip_.demo) power = m.loud(ClipSound::Game) * (0.0015 + 0.02 * std::pow(std::abs(std::sin(i * 0.37) * std::sin(i * 0.113 + 1)), 2.0));
    else if (!src.file.empty() && t >= src.start_ms) {
      const auto v = waves_.at(src.file, t - src.start_ms, next - src.start_ms);
      for (auto& k : tracks) if ((size_t)k.track < v.size()) power += std::pow((double)v[(size_t)k.track] * m.loud(k.kind), 2);
    }
    const float h = power <= 0 ? 1.f : std::max(1.f, (tall - 2) * (float)std::clamp((10 * std::log10(power) + 48) / 42, 0.0, 1.0));
    const float x = r.left + w * (float)i / (float)n;
    c.fill({x + 1, mid - h, x + 4, mid + h}, color, t >= ed.in() && t < ed.out() ? 0.85f : 0.25f, 1.5f);
  }
  // Whose it is right now.
  const std::string now = ed.parts()[(size_t)part_now()].who;
  for (auto& f : all) {
    if (f.who != now) continue;
    const float a = c.text_width(L"Sound: ", 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), b = c.text_width(f.name, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD), e = c.text_width(L", follows the view", 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const D2D1_RECT_F q{r.left + 4, r.top + 3, r.left + 24 + a + b + e, r.bottom - 3};
    c.fill(q, kNight, 0.86f, 6);
    float x = q.left + 9;
    for (auto& [t, tw, col] : {std::tuple{std::wstring(L"Sound: "), a, (UINT32)kText}, {f.name, b, f.color}, {std::wstring(L", follows the view"), e, (UINT32)kText}}) {
      c.text(t, {x, q.top, x + tw + 4, q.bottom}, 12.5f, col, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      x += tw;
    }
  }
}

// ---------------------------------------------------------------- the part you're in

static bool low_window(float h) { return h < 760; }

float LibraryWindow::part_height() const { return !crew_clip() ? 0.f : low_window(cv_.height()) ? 74.f : 112.f; }

void LibraryWindow::paint_slider(Canvas& c, D2D1_RECT_F r, const ClipTrack& tr, const ClipMix& m, const std::wstring& name) {
  const auto k = (size_t)tr.kind;
  const bool off = m.loud(tr.kind) <= 0;
  const UINT32 ink = off ? 0x8F8AB0 : kText;
  const float mid = (r.top + r.bottom) / 2;
  c.fill(r, kPanel2, full_ ? 0.8f : 1.f, 10);
  const D2D1_RECT_F b{r.left + 4, mid - 16, r.left + 38, mid + 16};
  if (hover_id_ == H_MUTE && hover_arg_ == (int)k) c.fill(b, 0xFFFFFF, 0.09f, 8);
  icon(c, kIconSpeaker, r.left + 11, mid - 10, 20, ink);
  icon(c, off ? kIconSilent : kIconSound, r.left + 11, mid - 10, 20, ink);
  c.hit(b, H_MUTE, (int)k);
  const std::wstring pct = m.muted[k] ? L"Muted" : std::format(L"{}%", (int)std::lround(m.volume[k] * 100));
  const float pw = c.text_width(pct, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 2;
  c.text(name, {r.left + 44, r.top + 6, r.right - 14 - pw, mid + 1}, 13, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  c.text(pct, {r.right - 12 - pw, r.top + 6, r.right - 12, mid + 1}, 12.5f, ink, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
  const float fy = r.bottom - 15;
  const D2D1_RECT_F f{r.left + 44, fy - 11, r.right - 12, fy + 11};
  clip_.fader[k] = f;
  c.fill({f.left, fy - 4, f.right, fy + 4}, kWell, 1, 4);
  const float level = loudness(clip_.sound ? clip_.sound->levels() : std::vector<float>{}, tr.track);
  meter(c, {f.left, fy - 4, f.left + (f.right - f.left) * level, fy + 4}, {f.left, fy}, {f.right, fy});
  const float px = f.left + 9 + m.volume[k] * (f.right - f.left - 18);
  const bool held = (drag_ == D_FADER && clip_.held == (int)k) || (hover_id_ == H_FADER && hover_arg_ == (int)k);
  c.fill({px - 9, fy - 11, px + 9, fy + 11}, held ? 0xFFFFFF : 0xDDD9F0, 1, 6);
  c.fill({px - 1, fy - 5, px + 1, fy + 5}, 0x4A4372, 1, 1);
  c.hit(f, H_FADER, (int)k);
}

void LibraryWindow::paint_part(Canvas& c, D2D1_RECT_F r) {
  const auto& parts = clip_.edit.parts();
  const int part = held_part();
  const ClipPart& p = parts[(size_t)part];
  Face f{p.who, L"Someone", kMuted, "", -1};
  for (auto& x : faces()) if (x.who == p.who) f = x;
  const bool low = low_window(cv_.height()), mine = p.who.empty(), instead = !mine && angle_id_.empty();
  c.fill(r, kPanel, full_ ? 0.92f : 1.f, 12);
  c.fill({r.left, r.top + 10, r.left + 3, r.bottom - 10}, f.color, 1, 1.5f);

  // Whose sound, and from when to when.
  const float x0 = r.left + 16, top = r.top + 8, bottom = top + (low ? 50.f : 54.f);
  c.text(L"Sound of", {x0, top + 5, x0 + 80, top + 27}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  const float sw = c.text_width(L"Sound of ", 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 4, label = 172;
  c.text(f.name, {x0 + sw, top + 5, x0 + label, top + 27}, 14, f.color, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  int64_t a = part ? p.at_ms : 0, b = part + 1 < (int)parts.size() ? parts[(size_t)part + 1].at_ms : clip_.edit.length();
  if (b > clip_.edit.in() && a < clip_.edit.out()) a = std::max(a, clip_.edit.in()), b = std::min(b, clip_.edit.out());
  c.text(instead ? L"Not recording: your view" : tenths(a) + L" to " + tenths(b), {x0, top + 26, x0 + label, top + 46}, 12.5f, instead ? kWarn : kSoft);

  // Its sliders, and how their screen fits if it isn't shaped like a video.
  const auto tracks = sound_tracks();
  const auto [w, h] = picture_size();
  const bool odd = own_shape(w, h);
  const float gap = 8, from = x0 + label + 8, shares = (float)std::max<size_t>(1, tracks.size()) + (odd ? 1.6f : 0.f);
  const float one = std::min(300.f, (r.right - 12 - from - gap * (shares - 1)) / shares);
  clip_.fader = {};
  clip_.upright = false;
  float x = from;
  for (auto& t : tracks) {
    std::wstring name = widen(sound_name(t.kind));
    if (t.kind == ClipSound::Mic) name = mine || instead ? L"Your mic" : f.name + L"\u2019s mic";
    paint_slider(c, {x, top, x + one, bottom}, t, p.mix, name);
    x += one + gap;
  }
  if (odd) paint_piece(c, {x + 4, top, std::min(r.right - 12, x + 4 + 330), bottom}, w, h);
  if (low) return;

  const float fy = bottom + 6, fb = fy + 28;
  float xr = r.right - 12;
  auto small = [&](const std::wstring& t, int id, bool on) {
    const float bw = c.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
    const D2D1_RECT_F q{xr - bw, fy, xr, fb};
    const bool hov = on && hover_id_ == id;
    c.stroke(q, 0xFFFFFF, hov ? 0.35f : on ? 0.16f : 0.07f, 14);
    c.text(t, q, 12.5f, kText, on ? 1.f : 0.35f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (on) c.hit(q, id);
    xr -= bw + 8;
  };
  const bool mixed = !(p.mix == ClipMix{});
  small(L"Back to 100%", H_MIX_RESET, mixed);
  if (std::count_if(parts.begin(), parts.end(), [&](auto& o) { return o.who == p.who; }) > 1) small(mine ? L"Use on all my parts" : L"Use on all of " + f.name + L"\u2019s parts", H_MIX_SPREAD, true);
  const bool twice = p.mix.discord_twice() && std::any_of(tracks.begin(), tracks.end(), [](auto& t) { return t.kind == ClipSound::Discord; });
  c.text(twice ? L"Discord plays twice now, because it\u2019s in Rest of system too. Turn one of them down." : L"Only changes this part. After a cut the sound starts at 100% again.",
         {x0, fy, xr, fb}, 12.5f, twice ? kWarn : kSoft);
}

int LibraryWindow::held_part() const {
  const bool held = (drag_ == D_FADER || drag_ == D_PIECE) && clip_.held_part < (int)clip_.edit.parts().size();
  return held ? clip_.held_part : part_now();
}

void LibraryWindow::paint_chips(Canvas& c, D2D1_RECT_F r) {
  const auto& parts = clip_.edit.parts();
  const std::string who = parts[(size_t)clip_.sel].who;
  const float mid = (r.top + r.bottom) / 2;
  float x = r.left;
  const std::wstring lead = L"This part:";
  c.text(lead, {x, r.top, x + 90, r.bottom}, 14, kSoft);
  x += c.text_width(lead, 14) + 10;
  auto chip = [&](const std::wstring& t, int id, int arg, UINT32 color, bool on) {
    const float w = c.text_width(t, 13, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 26;
    if (x + w > r.right) return;
    const D2D1_RECT_F q{x, mid - 16, x + w, mid + 16};
    const bool hov = hover_id_ == id && hover_arg_ == arg;
    if (on) c.fill(q, color, 1, 16);
    else if (hov) c.fill(q, color, 0.18f, 16);
    c.stroke(q, color, on ? 1.f : hov ? 0.95f : 0.65f, 16, 1.4f);
    c.text(t, q, 13, on ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    c.hit(q, id, arg);
    x += w + 7;
  };
  const auto all = faces();
  for (int i = 0; i < (int)all.size(); ++i) chip(all[(size_t)i].name, H_PART_WHO, i, all[(size_t)i].color, all[(size_t)i].who == who);
  if (clip_.sel > 0) chip(L"Remove cut", H_CUT_REMOVE, 0, 0x8F8AB0, false);
}

// ---------------------------------------------------------------- test pictures

void LibraryWindow::show_crew_clip(bool full, bool grid) {
  show_multicam(grid);
  const auto all = faces();
  if (all.size() < 3) return log_warn("screenshots: no friends for a crew clip");
  const std::string one = all[1].who, two = all[2].who;
  demo_shapes_ = {{one, {1440, 1080}}, {two, {5120, 1440}}};
  start_clip_mode();
  clip_.demo = true;
  auto& ed = clip_.edit;
  ed = ClipEdit(340'000, 372'000, ed.length());
  ed.cut(343'000, one);
  ed.cut(347'500, "");
  ed.cut(359'000, two);
  ed.cut(363'500, "");
  ed.mix(0).volume[(size_t)ClipSound::Discord] = 0.35f;
  fit_strip();
  scrub_ = 361'000;
  clip_.shown = ed.part_at(scrub_);
  angle_id_ = view_in_clip(clip_.shown, scrub_);
  clip_.sel = clip_.shown;
  full_demo_ = full_ = full;
  hover_id_ = 0;
  toast_.clear();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

}  // namespace gl::ui
