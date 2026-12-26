// The match screen's crew side: who else was playing, their kills, and everyone's view at once.
//
// Multicam: one big video is the clock and the one you hear. The small ones are players of
// their own, muted, that keep in step with it (follow()).
#include <windowsx.h>
#include <algorithm>
#include <format>
#include "gl/log.h"
#include "gl/match.h"
#include "gl/util.h"
#include "ui/library.h"
#include "ui/library_parts.h"

namespace fs = std::filesystem;

namespace gl::ui {
using nlohmann::json;

namespace {
// Everyone's own colour, on their tile and for their kills. Not the ones your own marks have.
constexpr UINT32 kFriends[] = {0xFF9A5B, 0x9BE564, 0xC3A6FF, 0xFFE07A, 0xFF7AC0, 0x7FD6FF};
constexpr float kLabel = 24;
}  // namespace

// ---------------------------------------------------------------- who was there

// How their recording lines up with this match: my time = their time + this.
int64_t LibraryWindow::offset_of(const std::string& owner, const std::string& session_id, const std::string& match_key, const std::string& start_utc) const {
  const Entry* e = match();
  if (!e) return 0;
  // CS2: a moment you both saw. League: the game's own clock. Neither trusts the PCs' clocks, which can be seconds apart.
  if (auto shared = shared_moment_offset(js(e->s.extra, "match_key"), match_key)) return *shared;
  const CrewPlayed* theirs = nullptr;
  if (played_for_ == e->s.id)
    for (auto& p : played_) if (p.owner == owner && p.session_id == session_id) theirs = &p;
  if (theirs && theirs->zero_ms)
    if (const auto mine = game_clock_zero(e->s.markers)) return *mine - *theirs->zero_ms;
  const auto a = parse_utc_iso(e->s.started_utc);
  const auto b = parse_utc_iso(start_utc);
  if (!a) return 0;
  return b ? *b - *a : theirs ? theirs->start_ms - *a : 0;
}

bool LibraryWindow::here(int video) const {
  if (video < 0 || video >= (int)crew().videos.size()) return false;
  if (demo_here_) return true;
  // Asked many times a second while everyone's view is playing: don't ask the disk each time.
  const ULONGLONG now = GetTickCount64();
  auto& seen = seen_here_[crew().videos[(size_t)video].id];
  if (seen && now - seen < 3000) return true;
  for (int i : parts_of(video)) if (!crew_cached(crew().videos[(size_t)i])) return false;
  seen = now;
  return true;
}

std::vector<int> LibraryWindow::parts_of(int video) const {
  const auto& all = crew().videos;
  const auto& v = all[(size_t)video];
  if (v.kind != "game") return {video};
  std::vector<int> out;
  for (int i = 0; i < (int)all.size(); ++i)
    if (all[(size_t)i].kind == "game" && all[(size_t)i].owner == v.owner && all[(size_t)i].session_id == v.session_id) out.push_back(i);
  std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return all[(size_t)a].range_start_ms < all[(size_t)b].range_start_ms; });
  return out;
}

int64_t LibraryWindow::bytes_of(int video) const {
  int64_t n = 0;
  for (int i : parts_of(video)) n += crew().videos[(size_t)i].bytes;
  return n;
}

double LibraryWindow::progress_of(int video) const {
  if (!hub_ || video < 0) return -1;
  double done = 0, total = 0;
  bool busy = false;
  for (int i : parts_of(video)) {
    const auto& v = crew().videos[(size_t)i];
    total += (double)v.bytes;
    if (crew_cached(v)) { done += (double)v.bytes; continue; }
    const auto t = hub_->transfers().find(v.id);
    if (!t) continue;
    if (t->state == Transfer::Failed) return -2;
    if (t->state < Transfer::Done) { busy = true; done += (double)t->done; }
  }
  return busy ? std::clamp(done / std::max(1.0, total), 0.0, 1.0) : -1;
}

std::vector<LibraryWindow::Mate> LibraryWindow::mates() const {
  std::vector<Mate> out;
  const Entry* e = match();
  if (!e) return out;
  const std::string key = js(e->s.extra, "match_key");
  if (key.empty()) return out;
  auto one = [&](const std::string& owner, const std::string& name, const std::string& session, const std::string& their_key, const std::string& start) -> Mate& {
    for (auto& m : out) if (m.owner == owner) return m;
    Mate m;
    m.owner = owner;
    m.name = w(name);
    size_t i = 0;  // by their place in the crew, so it's the same in every match
    for (; i < crew().members.size() && crew().members[i].username != owner; ++i) {}
    m.color = kFriends[i % std::size(kFriends)];
    m.offset_ms = offset_of(owner, session, their_key, start);
    out.push_back(m);
    return out.back();
  };
  if (played_for_ == e->s.id)
    for (int i = 0; i < (int)played_.size(); ++i) {
      const auto& p = played_[(size_t)i];
      if (p.owner == crew().me || !same_match(key, p.match_key)) continue;
      one(p.owner, p.owner_name, p.session_id, p.match_key, "").played = i;
    }
  for (int i = 0; i < (int)crew().videos.size(); ++i) {
    const auto& v = crew().videos[(size_t)i];
    if (v.owner == crew().me || (v.kind != "multicam" && v.kind != "game") || !same_match(key, v.match_key)) continue;
    Mate& m = one(v.owner, v.owner_name, v.session_id, v.match_key, v.start_utc);
    if (v.kind == "game") m.full = parts_of(i).front();
    else m.copy = i;
    m.lan |= v.lan;
  }
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.name < b.name; });
  return out;
}

std::vector<LibraryWindow::MateKill> LibraryWindow::mate_kills(const std::vector<Mate>& ms) const {
  std::vector<MateKill> out;
  const Entry* e = match();
  if (!e) return out;
  for (int i = 0; i < (int)ms.size(); ++i) {
    if (ms[(size_t)i].played < 0) continue;
    for (auto& m : played_[(size_t)ms[(size_t)i].played].moments) {
      const int64_t t = m.t + ms[(size_t)i].offset_ms;
      if (is_kill(m.label, m.kind) && m.label != "MVP" && !(m.label == "Ace" && m.weight != "high") && t >= 0 && t <= e->s.duration_ms()) out.push_back({i, t, w(m.label)});
    }
  }
  std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.t < b.t; });
  // The double kill is told a moment after the second kill it's made of: one line, the bigger one.
  std::vector<MateKill> tidy;
  for (auto& k : out) {
    auto before = std::find_if(tidy.rbegin(), tidy.rend(), [&](auto& o) { return o.mate == k.mate; });
    if (before != tidy.rend() && k.t - before->t < 1500 && (before->label == L"Kill" || before->label == L"Headshot") && k.label != L"Kill" && k.label != L"Headshot") { before->label = k.label; before->t = k.t; }
    else tidy.push_back(k);
  }
  return tidy;
}

// The server knows who played; asked when a match opens, and again while it's open.
void LibraryWindow::ask_who_played(bool now) {
  const Entry* e = match();
  if (!e || !hub_ || page_ != Page::Match || !crew().configured) return;
  if (!now && played_for_ == e->s.id && GetTickCount64() - played_at_ < 30'000) return;
  const auto began = parse_utc_iso(e->s.started_utc);
  if (!began) return;
  if (played_for_ != e->s.id) played_.clear();
  played_for_ = e->s.id;
  played_at_ = GetTickCount64();
  // From well before, for someone who was in a game of their own all along.
  const std::string path = hub_->demo() ? "/api/played" : std::format("/api/played?from={}&to={}", *began - 3 * 3'600'000LL, *began + e->s.duration_ms());
  hub_->call("GET", path, nullptr, [this, id = e->s.id](const CrewHub::Answer& a) {
    if (!a.ok || played_for_ != id) return;  // an older server doesn't know: then it's only their videos
    played_ = read_played(a.body);
    InvalidateRect(hwnd_, nullptr, FALSE);
  });
}

// ---------------------------------------------------------------- views

std::string LibraryWindow::view_of(const Mate& m, bool big) const {
  for (int v : {big ? m.full : m.copy, big ? m.copy : m.full}) if (here(v)) return crew().videos[(size_t)v].id;
  return {};
}

std::vector<std::string> LibraryWindow::all_views() const {
  std::vector<std::string> out{""};
  for (auto& m : mates()) if (auto id = view_of(m, false); !id.empty()) out.push_back(id);
  return out;
}

std::string LibraryWindow::owner_of(const std::string& id) const {
  if (!id.empty()) for (auto& v : crew().videos) if (v.id == id) return v.owner;
  return {};
}

LibraryWindow::Source LibraryWindow::source_of(const std::string& id, int64_t t) const {
  const Entry* e = match();
  if (!e) return {};
  if (!id.empty()) {
    Source best;
    std::vector<int> parts;
    for (int i = 0; i < (int)crew().videos.size() && parts.empty(); ++i) if (crew().videos[(size_t)i].id == id) parts = parts_of(i);
    const auto list = angles();
    for (int i : parts)
      for (auto& a : list) {
        if (a.video != i || !a.cached || (!best.file.empty() && t < a.offset_ms)) continue;
        const auto& v = crew().videos[(size_t)i];
        best = {crew_cache_file(v.id), a.offset_ms, v.duration_ms > 0 ? v.duration_ms : INT64_MAX / 4};
      }
    return best;
  }
  // A session has one file unless the game changed resolution: find the part.
  const MediaFile* part = nullptr;
  for (auto& f : e->s.files)
    if (t >= f.start_ms || !part) part = &f;
  if (!part) return {};
  return {fs::path(e->folder) / widen(part->name), part->start_ms, part->duration_ms > 0 ? part->duration_ms : INT64_MAX / 4};
}

void LibraryWindow::watch_mate(int i, int64_t at) {
  const auto ms = mates();
  if (i < 0 || i >= (int)ms.size()) return;
  const Mate& m = ms[(size_t)i];
  if (const auto id = view_of(m); !id.empty()) {
    if (multicam_) show_big(view_of(m, false));
    else angle_id_ = id;
    return play_from(at);
  }
  if (multicam_) {  // that moment at least, from the one that's big now
    toast(m.name + L"\u2019s view isn\u2019t here yet.");
    return play_from(at);
  }
  const int v = m.copy >= 0 ? m.copy : m.full;
  if (v < 0) return toast(m.name + L"\u2019s video isn\u2019t on the server.");
  angle_id_ = crew().videos[(size_t)v].id;
  download_video(v, true, at);
}

void LibraryWindow::full_quality_menu(int i) {
  const auto ms = mates();
  const Entry* e = match();
  if (!e || i < 0 || i >= (int)ms.size()) return;
  const Mate m = ms[(size_t)i];
  const int64_t t = pos_ms() - m.offset_ms;  // their time
  int64_t length = m.copy >= 0 ? crew().videos[(size_t)m.copy].duration_ms : m.played >= 0 ? played_[(size_t)m.played].duration_ms : 0;
  if (length <= 0) length = e->s.duration_ms();
  const int64_t a = std::clamp<int64_t>(t - 30'000, 0, std::max<int64_t>(0, length - 1000)), b = std::min(length, std::max<int64_t>(a + 1000, t + 30'000));
  HMENU menu = CreatePopupMenu();
  if (m.full >= 0) {
    // From LAN Mode the whole recording is on the server already: nobody has to be asked.
    AppendMenuW(menu, MF_STRING | (here(m.full) ? MF_GRAYED : 0), 1, here(m.full) ? L"The whole match is here" : (L"Get the whole match (" + w(format_bytes((uint64_t)bytes_of(m.full))) + L")").c_str());
  }
  AppendMenuW(menu, MF_STRING, 2, std::format(L"Ask for this minute ({} \u2013 {})", w(format_duration(a + m.offset_ms)), w(format_duration(b + m.offset_ms))).c_str());
  if (m.full < 0) AppendMenuW(menu, MF_STRING, 3, L"Ask for the whole match");
  POINT p;
  GetCursorPos(&p);
  const int r = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN, p.x, p.y, 0, hwnd_, nullptr);
  DestroyMenu(menu);
  if (r == 1) return download_video(m.full, false);
  if (r != 2 && r != 3) return;
  CrewVideo v;
  if (m.copy >= 0) v = crew().videos[(size_t)m.copy];
  else if (m.played >= 0) {
    const auto& p2 = played_[(size_t)m.played];
    v.owner = p2.owner;
    v.owner_name = p2.owner_name;
    v.session_id = p2.session_id;
    v.game_id = p2.game_id;
    v.game = p2.game;
    v.match_key = p2.match_key;
    v.start_utc = utc_iso(p2.start_ms);
  } else return;
  ask_for(v, r == 3 ? 0 : a, r == 3 ? length : b);
}

// ---------------------------------------------------------------- multicam

void LibraryWindow::start_multicam() {
  if (multicam_) return;
  const auto ms = mates();
  int coming = 0;
  int64_t bytes = 0;
  for (auto& m : ms) {
    if (!view_of(m).empty()) continue;
    // The small copy first: it's quick, and the big one can come later.
    const int v = m.copy >= 0 ? m.copy : m.full;
    if (v < 0) continue;
    ++coming;
    bytes += bytes_of(v);
    if (!hub_->demo()) download_video(v, false);
  }
  multicam_ = true;
  // Waiting for someone's view with your own still on? Then your own is the big one.
  if (!demo_here_ && !angle_id_.empty() && source_of(angle_id_, 0).file.empty()) angle_id_.clear();
  if (coming) toast(std::format(L"Getting {} more view{} ({}). They join in when they\u2019re here.", coming, coming == 1 ? L"" : L"s", w(format_bytes((uint64_t)bytes))));
  if (demo_here_) return;
  if (!player_.is_open()) play_from(0);
  set_pace();
  follow();
}

void LibraryWindow::stop_multicam() {
  if (!multicam_) return;
  multicam_ = false;
  cams_.clear();
  set_pace();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::show_multicam(bool grid) {
  demo_here_ = true;
  multicam_ = false;
  grid_ = grid;
  start_multicam();
  toast_.clear();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// They trade places: the small one is already playing, so there's no wait.
void LibraryWindow::show_big(const std::string& id) {
  if (owner_of(id) == owner_of(angle_id_)) return;
  if (demo_here_) { angle_id_ = id; InvalidateRect(hwnd_, nullptr, FALSE); return; }
  const int64_t at = player_.is_open() ? pos_ms() : 0;
  const bool on = player_.playing();
  for (auto& c : cams_) {
    if (c.id != id || !c.p || !c.p->is_open()) continue;
    c.p->rate(1);
    player_.swap(*c.p);
    std::swap(c.id, angle_id_);
    audio_ = angle_id_.empty() ? player_.audio_track() : 0;
    c.jump = false;
    if (on && !player_.playing()) play_from(at);  // it was waiting, not in the game yet
    // The original is here too: the big one deserves it. The small copy already shows the moment.
    for (auto& m : mates())
      if (const auto best = view_of(m); m.owner == owner_of(id) && !best.empty() && best != id) {
        angle_id_ = best;
        play_from(at);
        if (!on) player_.pause();
      }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return;
  }
  angle_id_ = id;
  play_from(at);
}

// Every small view: the right file, the right moment, and in step with the big one.
void LibraryWindow::follow() {
  if (!multicam_ || demo_here_ || scrub_ >= 0) return;  // while the timeline is dragged only the big one goes along
  const auto want = all_views();
  const std::string big = owner_of(angle_id_);
  std::erase_if(cams_, [&](const Cam& c) { return owner_of(c.id) == big || std::find(want.begin(), want.end(), c.id) == want.end(); });
  for (auto& id : want)
    if (owner_of(id) != big && std::none_of(cams_.begin(), cams_.end(), [&](auto& c) { return c.id == id; })) {
      Cam c;
      c.id = id;
      c.p = std::make_unique<VideoPlayer>();
      c.p->mute(true);
      cams_.push_back(std::move(c));
    }
  if (!player_.is_open()) return;
  const int64_t t = pos_ms();
  const bool on = player_.playing();
  const ULONGLONG now = GetTickCount64();
  for (auto& c : cams_) {
    const Source s = source_of(c.id, t);
    if (s.file.empty()) continue;
    if (c.p->file() != s.file) {
      if (now - c.jumped < 3000 && c.jumped) continue;  // it wouldn't open a moment ago
      c.jumped = now;
      if (!c.p->open(hwnd_, s.file, 0)) continue;
      c.jumped = 0;
      c.jump = true;
      c.p->on_click = [this, p = c.p.get()] {
        for (auto& o : cams_)
          if (o.p.get() == p) return crew_clip() ? cut_to(owner_of(o.id)) : show_big(std::string(o.id));
      };
    }
    c.p->tick();
    if (t < s.start_ms || t > s.start_ms + s.length_ms) {  // they weren't recording then
      if (c.p->playing()) c.p->pause();
      c.jump = true;
      continue;
    }
    const int64_t to = t - s.start_ms, ahead = c.p->position_ms() - to;
    if (c.jump || (std::llabs(ahead) > (on ? 1500 : 80) && now - c.jumped > (on ? c.patience : 1500))) {
      // A PC that can't keep up with all of them: jumping after it again and again only makes it flash.
      if (!c.jump && on) c.patience = now - c.jumped < c.patience * 2 + 3000 ? std::min<ULONGLONG>(c.patience * 2, 24'000) : 1500;
      c.p->rate(1);
      on ? c.p->seek(to + (c.jump ? 0 : 150)) : c.p->show(to);  // a jump takes a moment itself
      c.jump = false;
      c.jumped = now;
    } else if (on && c.p->playing() && now - c.jumped > 700) {
      if (!c.p->rate(catch_up_rate(ahead, c.p->rate())) && std::llabs(ahead) > 200 && now - c.jumped > 1500) c.jump = true;
    }
    if (on != c.p->playing()) on ? c.p->play() : c.p->pause();
  }
}

void LibraryWindow::place_cams() {
  const float s = (float)GetDpiForWindow(hwnd_) / 96.f;
  const int64_t t = player_.is_open() ? pos_ms() : 0;
  for (auto& c : cams_) {
    if (!c.p || !c.p->is_open()) continue;
    const Source src = source_of(c.id, t);
    const bool on = (!full_ || (crew_clip() && bar_a_ > 0)) && !save_.open && !src.file.empty() && t >= src.start_ms && t <= src.start_ms + src.length_ms && c.at.right > c.at.left;
    if (!on) { c.p->place({}); continue; }  // what's drawn there says why
    c.p->place({(LONG)std::lround(c.at.left * s), (LONG)std::lround(c.at.top * s), (LONG)std::lround(c.at.right * s), (LONG)std::lround(c.at.bottom * s)});
  }
}

// ---------------------------------------------------------------- drawing

void LibraryWindow::pill(D2D1_RECT_F r, const std::wstring& t, int id, int arg, bool accent) {
  const bool hov = hover_id_ == id && hover_arg_ == arg;
  const float rad = (r.bottom - r.top) / 2;
  if (accent) cv_.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.87f, rad);
  else cv_.fill(r, hov ? 0x2A2550 : kPanel2, 1, rad);
  cv_.stroke(r, 0xFFFFFF, hov ? 0.22f : 0.09f, rad);
  cv_.text(t, r, 12.5f, accent ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
  cv_.hit(r, id, arg);
}

// The space beside the video, or a tab in a small window.
void LibraryWindow::paint_crew(D2D1_RECT_F r, const Entry& e, bool beside) {
  cv_.fill(r, kPanel, 1, 12);
  if (multicam_ && beside) return paint_multicam({r.left + 12, r.top + 10, r.right - 12, r.bottom - 10}, false);
  const auto ms = mates();
  const float x = r.left + 16, rw = r.right - 16;
  float y = r.top + 14;
  cv_.text(L"CREW IN THIS MATCH", {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 26;

  // Who was playing something else meanwhile.
  std::wstring others;
  const auto began = parse_utc_iso(e.s.started_utc);
  if (played_for_ == e.s.id && began)
    for (auto& p : played_) {
      if (p.owner == crew().me || std::any_of(ms.begin(), ms.end(), [&](auto& m) { return m.owner == p.owner; })) continue;
      if (p.start_ms + p.duration_ms < *began || p.start_ms > *began + e.s.duration_ms()) continue;
      others += (others.empty() ? L"" : L"\n") + w(p.owner_name) + L" played " + w(p.game.empty() ? "something else" : p.game);
    }

  crew_box_ = {};
  if (ms.empty()) {
    const std::wstring t = !crew().configured ? L"Join a crew and you\u2019ll see here which friends were in the same match, their kills, and everyone\u2019s view side by side."
                           : js(e.s.extra, "match_key").empty() ? L"This recording doesn\u2019t know which match it was, so friends can\u2019t be matched to it."
                                                                : L"Nobody else from your crew was in this match.";
    const float h = cv_.para_height(t, rw - x, 13);
    cv_.para(t, {x, y, rw, y + h + 4}, 13, kMuted);
    y += h + 16;
    if (!others.empty()) {
      cv_.text(L"MEANWHILE", {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.para(others, {x, y + 24, rw, r.bottom - 8}, 13, kText);
    }
    return;
  }

  // Everyone's view at once.
  int views = 0;
  int64_t to_get = 0;
  for (auto& m : ms) {
    const int v = m.copy >= 0 ? m.copy : m.full;
    if (v < 0) continue;
    ++views;
    if (view_of(m).empty()) to_get += bytes_of(v);
  }
  if (views) {
    pill({x, y, rw, y + 34}, multicam_ ? L"Stop multicam" : L"\u25b6  Start multicam", H_MULTICAM, 0, !multicam_);
    y += 38;
    cv_.text(to_get ? std::format(L"{} views, low quality first ({})", views + 1, w(format_bytes((uint64_t)to_get))) : std::format(L"{} views, side by side", views + 1), {x, y, rw, y + 18}, 12, kMuted,
             1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    y += 26;
  }

  crew_box_ = {r.left, y, r.right, r.bottom - 8};
  cv_.push_clip(crew_box_);
  const float top = y, view = crew_box_.bottom - crew_box_.top;
  crew_scroll_ = std::clamp(crew_scroll_, 0.f, std::max(0.f, crew_content_h_ - view));
  y -= crew_scroll_;
  auto hit_in = [&](D2D1_RECT_F b) { return b.bottom <= crew_box_.bottom + 6 && b.top >= crew_box_.top - 6; };
  for (int i = 0; i < (int)ms.size(); ++i) {
    const Mate& m = ms[(size_t)i];
    const std::string id = view_of(m);
    const bool on = !id.empty() && id == angle_id_ && player_.is_open();
    const D2D1_RECT_F c{r.left + 8, y, r.right - 8, y + 80};
    cv_.fill(c, on ? 0x221D45 : kPanel2, 1, 10);
    cv_.fill({c.left, c.top + 10, c.left + 3, c.bottom - 10}, m.color, 1, 1.5f);
    const json none = json::object();
    const json& score = m.played >= 0 ? played_[(size_t)m.played].score : none;
    const std::wstring kda = score.contains("kills") ? kda_text(score) : L"";
    const float kw = kda.empty() ? 0 : cv_.text_width(kda, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const float name_max = c.right - 14 - kw - 12 - (m.lan ? 36 : 0);
    cv_.text(m.name, {c.left + 14, c.top + 7, name_max, c.top + 28}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (m.lan) cv_.tag(c.left + 14 + std::min(cv_.text_width(m.name, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD), name_max - c.left - 14) + 7, c.top + 18, L"LAN", kCyan);
    if (!kda.empty()) cv_.text(kda, {c.right - 14 - kw - 2, c.top + 7, c.right - 14, c.top + 28}, 13.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
    std::wstring line = headline(score);
    const int v = m.copy >= 0 ? m.copy : m.full;
    if (v < 0) line += (line.empty() ? L"" : L" \u00b7 ") + std::wstring(L"no video on the server");
    else if (on) line += (line.empty() ? L"" : L" \u00b7 ") + std::wstring(here(m.full) ? L"watching, full quality" : L"watching");
    cv_.text(line, {c.left + 14, c.top + 27, c.right - 14, c.top + 45}, 12, kMuted);
    const D2D1_RECT_F b1{c.left + 12, c.top + 48, c.left + 12 + (c.right - c.left - 32) * 0.44f, c.top + 73}, b2{b1.right + 8, b1.top, c.right - 12, b1.bottom};
    if (v >= 0) {
      std::wstring t = id.empty() ? L"\u2193  Watch" : L"\u25b6  Watch";
      if (const double f = id.empty() ? progress_of(v) : -1; f >= 0) t = std::format(L"{}%", (int)(f * 100));
      if (hit_in(b1)) pill(b1, t, H_MATE_WATCH, i);
    }
    if (hit_in(b2)) {
      std::wstring t = L"Full quality  \u25be";
      if (const double f = progress_of(m.full); f >= 0) t = std::format(L"Full quality {}%", (int)(f * 100));
      pill(b2, t, H_MATE_FULL, i);
    }
    y += 88;
  }

  // Their kills, seen by them.
  if (!kills_.empty()) {
    y += 4;
    cv_.text(L"SEE THEIR KILLS", {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    y += 22;
    for (int i = 0; i < (int)kills_.size(); ++i, y += 26) {
      if (y + 26 < crew_box_.top || y > crew_box_.bottom) continue;
      const auto& k = kills_[(size_t)i];
      const Mate& m = ms[(size_t)k.mate];
      const D2D1_RECT_F rr{r.left + 8, y, r.right - 8, y + 25};
      if (hover_id_ == H_MATE_KILL && hover_arg_ == i) cv_.fill(rr, kPanel2, 1, 6);
      cv_.text(w(format_duration(k.t)), {rr.left + 8, rr.top, rr.left + 56, rr.bottom}, 12.5f, kMuted);
      cv_.circle({rr.left + 62, (rr.top + rr.bottom) / 2}, 4, m.color);
      cv_.text(m.name + L" \u00b7 " + k.label, {rr.left + 73, rr.top, rr.right - 6, rr.bottom}, 13, kText);
      cv_.hit({rr.left, std::max(rr.top, crew_box_.top), rr.right, std::min(rr.bottom, crew_box_.bottom)}, H_MATE_KILL, i);
    }
  }
  if (!others.empty()) {
    y += 8;
    cv_.text(L"MEANWHILE", {x, y, rw, y + 18}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const float h = cv_.para_height(others, rw - x, 13);
    cv_.para(others, {x, y + 22, rw, y + 26 + h}, 13, kText);
    y += 30 + h;
  }
  crew_content_h_ = y + crew_scroll_ - top;
  cv_.pop_clip();
}

// One view that isn't a window (yet): why there's no picture.
void LibraryWindow::paint_tile(Canvas& c, D2D1_RECT_F pic, const std::string& id) {
  c.fill(pic, 0x000000, 1, 8);
  if (demo_here_ && !entries_.empty()) {
    // Test pictures: a frame from another match stands in for the video.
    size_t n = 0;
    for (char k : id) n = n * 7 + (unsigned char)k;
    const Entry& o = entries_[(size_t)std::max(0, match_index() + (id.empty() ? 0 : 1 + (int)(n % 4))) % entries_.size()];
    if (c.picture(thumb_of(o.folder, o.s), pic, 8)) return;
  }
  const Source s = source_of(id, player_.is_open() ? pos_ms() : 0);
  const int64_t t = player_.is_open() ? pos_ms() : 0;
  c.text(s.file.empty() ? L"Not here yet" : t < s.start_ms ? L"Not in the game yet" : t > s.start_ms + s.length_ms ? L"Their recording is over" : L"Opening\u2026", pic, 12.5f, kMuted, 1,
           DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void LibraryWindow::wait_for(Canvas& c, D2D1_RECT_F pic, int video) {
  c.fill(pic, 0x000000, 1, 8);
  std::wstring say = L"Waiting for the video";
  const double f = progress_of(video);
  if (f >= 0) {
    say = std::format(L"On its way, {}%", (int)(f * 100));
    c.fill({pic.left + 16, pic.bottom - 18, pic.right - 16, pic.bottom - 13}, 0xFFFFFF, 0.12f, 2.5f);
    c.hgrad({pic.left + 16, pic.bottom - 18, pic.left + 16 + (pic.right - pic.left - 32) * (float)f, pic.bottom - 13}, kCyan, kViolet, 1, 2.5f);
  } else if (f < -1.5) say = L"Couldn\u2019t get it";
  c.text(say, pic, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void LibraryWindow::paint_multicam(D2D1_RECT_F r, bool grid) {
  const auto ms = mates();
  // The heading: what you hear, and the ways to look at it.
  float x = r.right;
  auto top_pill = [&](const std::wstring& t, int id) {
    const float pw = cv_.text_width(t, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 22;
    pill({x - pw, r.top, x, r.top + 26}, t, id);
    x -= pw + 6;
  };
  top_pill(L"Stop", H_MULTICAM);
  top_pill(grid ? L"One big" : L"All the same", H_GRID);
  cv_.text(L"MULTICAM", {r.left + 4, r.top, x, r.top + 26}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  const D2D1_RECT_F room{r.left, r.top + 36, r.right, r.bottom};

  // Who's shown: everyone whose view is here, then the ones on their way.
  struct Tile { std::string id; int mate = -1; bool here = true; };
  std::vector<Tile> tiles;
  if (grid || !angle_id_.empty()) tiles.push_back({"", -1, true});
  for (int i = 0; i < (int)ms.size(); ++i) {
    const auto id = view_of(ms[(size_t)i], false);
    if (!id.empty() && ms[(size_t)i].owner == owner_of(angle_id_) && !grid) continue;
    if (ms[(size_t)i].copy < 0 && ms[(size_t)i].full < 0) continue;
    tiles.push_back({id, i, !id.empty()});
  }
  for (auto& c : cams_) c.at = {};
  if (tiles.empty()) {
    cv_.para(L"Nobody\u2019s video is on the server any more.", {room.left + 4, room.top, room.right, room.bottom}, 13, kMuted);
    return;
  }
  const float W = room.right - room.left, H = room.bottom - room.top, gap = 10;
  const Tiles lay = fit_tiles((int)tiles.size(), W, H, gap, kLabel);
  const int cols = lay.cols;
  const float tw = lay.w;
  const float th = tw * 9 / 16, rows = (float)lay.rows;
  const float left = room.left + (W - (tw * (float)cols + gap * (float)(cols - 1))) / 2, up = grid ? room.top + std::max(0.f, (H - rows * (th + kLabel) - gap * (rows - 1)) / 2) : room.top;
  for (int i = 0; i < (int)tiles.size(); ++i) {
    const Tile& t = tiles[(size_t)i];
    const Mate* m = t.mate >= 0 ? &ms[(size_t)t.mate] : nullptr;
    // A last row that isn't full stands in the middle.
    const int in_row = i / cols == ((int)tiles.size() - 1) / cols ? ((int)tiles.size() - 1) % cols + 1 : cols;
    const float tx = left + ((float)(i % cols) + (float)(cols - in_row) / 2) * (tw + gap), ty = up + (float)(i / cols) * (th + kLabel + gap);
    const D2D1_RECT_F pic{tx, ty, tx + tw, ty + th};
    const bool big = grid && t.here && (m ? m->owner : std::string()) == owner_of(angle_id_), hov = hover_id_ == H_VIEW && hover_arg_ == i;
    if (big) video_ = pic;
    else for (auto& c : cams_) if (t.here && c.id == t.id) c.at = pic;
    if (t.here) paint_tile(cv_, pic, t.id);
    else wait_for(cv_, pic, m && m->copy >= 0 ? m->copy : m ? m->full : -1);
    // The name goes below: a video is a window of its own and hides what's drawn on it.
    const UINT32 color = m ? m->color : kCyan;
    if (big || hov) cv_.stroke({pic.left - 2, pic.top - 2, pic.right + 2, pic.bottom + 2}, color, big ? 0.95f : 0.6f, 9, 2);
    cv_.circle({tx + 7, pic.bottom + 13}, 4, color);
    const std::wstring name = m ? m->name : L"You";
    const Entry* e = match();
    const json* score = m && m->played >= 0 ? &played_[(size_t)m->played].score : !m && e ? &e->stats : nullptr;
    const std::wstring kda = score && score->contains("kills") ? kda_text(*score) : L"";
    const float kw = kda.empty() || tw < 130 ? 0 : cv_.text_width(kda, 12.5f) + 6;
    cv_.text(name + (big ? L" \u00b7 sound on" : L""), {tx + 17, pic.bottom + 2, tx + tw - kw, pic.bottom + kLabel}, 13, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (kw) cv_.text(kda, {tx + tw - kw, pic.bottom + 2, tx + tw, pic.bottom + kLabel}, 12.5f, kMuted, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (t.here && !big) cv_.hit({pic.left, pic.top, pic.right, pic.bottom + kLabel}, H_VIEW, i);
  }
  shown_.clear();
  for (auto& t : tiles) shown_.push_back(t.id);
}

}  // namespace gl::ui
