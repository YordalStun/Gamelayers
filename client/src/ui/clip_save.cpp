// The save window of the clip editor: what it's called, how good, how large and where it goes.
#include "ui/library.h"
#include "ui/library_parts.h"
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "gl/background.h"
#include "gl/log.h"
#include "gl/util.h"
#include "ui/settings.h"
#include "ui/svg_path.h"
#include "../guard.h"
#include "../muxer.h"

namespace gl::ui {

using nlohmann::json;

namespace {

constexpr UINT32 kDiscord = 0x5865F2;

std::wstring megabytes(int64_t bytes) {
  const double m = (double)bytes / 1e6;
  return m >= 1000 ? std::format(L"{:.1f} GB", m / 1000) : m >= 100 ? std::format(L"{:.0f} MB", m) : std::format(L"{:.1f} MB", m);
}

std::wstring look_of(const ClipOutput& o) {
  // By its short side: 2560 x 1440 is 1440p, and so is an ultrawide of 3440 x 1440.
  return std::format(L"{}p, {} fps", std::min(o.width, o.height), o.fps);
}

// The file itself on the clipboard: Ctrl+V in Discord sends it, in a folder it copies it.
bool copy_file(HWND hwnd, const fs::path& file) {
  const std::wstring p = file.wstring();
  const size_t bytes = sizeof(DROPFILES) + (p.size() + 2) * sizeof(wchar_t);
  HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
  if (!mem) return false;
  auto* d = static_cast<DROPFILES*>(GlobalLock(mem));
  d->pFiles = sizeof(DROPFILES);
  d->fWide = TRUE;
  std::copy(p.begin(), p.end(), reinterpret_cast<wchar_t*>(d + 1));
  GlobalUnlock(mem);
  if (!OpenClipboard(hwnd)) { GlobalFree(mem); return false; }
  EmptyClipboard();
  const bool ok = SetClipboardData(CF_HDROP, mem) != nullptr;
  CloseClipboard();
  if (!ok) GlobalFree(mem);
  return ok;
}

}  // namespace

fs::path LibraryWindow::clips_folder() const { return choices_.dir.empty() ? fs::path(root_) / L"Clips" : fs::path(choices_.dir); }

// What the clip is made of: every part in the file it's in, and how that file looks.
LibraryWindow::ClipSource LibraryWindow::clip_source() const {
  ClipSource out;
  const Entry* e = match();
  if (!e) return out;
  const auto ms = mates();
  for (const auto& p : clip_.edit.pieces()) {
    const ClipPart& part = clip_.edit.parts()[(size_t)p.part];
    std::string theirs;
    for (auto& m : ms) if (m.owner == part.who) theirs = view_of(m);  // the best one that's here
    // A recording comes in more files if the game changed its size.
    for (int64_t t = p.from_ms; t < p.to_ms;) {
      std::string id = theirs;
      Source src = source_of(id, t);
      int64_t end = p.to_ms;
      if (!id.empty() && (src.file.empty() || t < src.start_ms || t >= src.start_ms + src.length_ms)) {
        if (!src.file.empty() && src.start_ms > t) end = std::min(end, src.start_ms);
        id.clear();  // they weren't recording then: what you saw
        src = source_of(id, t);
      }
      if (src.file.empty()) break;
      if (id.empty()) { for (auto& f : e->s.files) if (f.start_ms > t) end = std::min(end, f.start_ms); }
      else if (const Source next = source_of(id, end - 1); next.file != src.file && next.start_ms > t) end = std::min(end, next.start_ms);
      else end = std::min(end, src.start_ms + src.length_ms);
      if (end <= t) end = p.to_ms;
      RenderPiece r;
      r.file = src.file;
      r.from_ms = std::max<int64_t>(0, t - src.start_ms);
      r.to_ms = end - src.start_ms;
      r.pan = part.pan;
      r.whole = part.whole;
      std::vector<ClipTrack> tracks{{0, ClipSound::All}};
      if (id.empty()) tracks = clip_tracks(e->s);
      else for (auto& v : crew().videos) if (v.id == id) tracks = clip_tracks(v.tracks);
      for (auto& k : tracks) r.sounds.push_back({k.track, k.kind, part.mix.loud(k.kind), k.kind == ClipSound::Mic && (mic_mono_ || !id.empty())});
      Frame f = frame_of(id, t);
      // Their original of these seconds instead of the small copy, if it's here.
      const CrewVideo* small = nullptr;
      if (!id.empty()) for (auto& v : crew().videos) if (v.kind == "multicam" && crew_cache_file(v.id) == src.file) small = &v;
      if (small) {
        SmallPart q{out.pieces.size(), p.part, small->owner, small->session_id, w(small->owner_name), r.from_ms, r.to_ms};
        const int o = original_of(q.owner, q.session, q.from_ms, q.to_ms);
        if (o >= 0 && here(o) && !demo_here_) {
          const auto& v = crew().videos[(size_t)o];
          r.file = crew_cache_file(v.id);
          r.from_ms = std::max<int64_t>(0, q.from_ms - v.range_start_ms);
          r.to_ms = r.from_ms + q.to_ms - q.from_ms;
          r.sounds.clear();
          for (auto& k : clip_tracks(v.tracks)) r.sounds.push_back({k.track, k.kind, part.mix.loud(k.kind), k.kind == ClipSound::Mic});
          const ViewInfo& i = info_of(r.file);
          if (i.w > 0) f = {i.w, i.h, picture_at(i.spans, r.from_ms, i.w, i.h)};
        } else out.small.push_back(std::move(q));
      }
      const ViewInfo& look = info_of(r.file);
      r.picture = look.spans;
      if (f.in.h > out.h) out.w = f.in.w, out.h = f.in.h;
      out.kbps = std::max(out.kbps, look.kbps);
      out.fps = std::max(out.fps, look.fps);
      out.pieces.push_back(std::move(r));
      t = end;
    }
  }
  if (out.h <= 0) out.w = 1920, out.h = 1080;
  if (out.fps <= 0) out.fps = 60;
  // The clip's own shape: a normal video, or the whole screen the way it is.
  const bool whole = !clip_.edit.crew() && clip_.edit.parts()[0].whole;
  if (!whole) {
    const CropRect k = crop_to_fill(out.w, out.h, 16.0 / 9, 0.5f);
    out.cropped = k.w != out.w || k.h != out.h;
    out.w = k.w;
    out.h = k.h;
  }
  out.one = out.pieces.size() == 1 && !out.cropped;
  return out;
}

ClipOutput LibraryWindow::save_plan() const {
  const auto& s = save_.from;
  return plan_clip(save_.how, clip_.edit.out() - clip_.edit.in(), s.w, s.h, s.fps, s.kbps, s.one);
}

void LibraryWindow::open_save() {
  const Entry* e = match();
  if (!e || !clip_.on) return;
  if (player_.is_open()) player_.pause();
  clip_.preview = false;
  save_.open = true;
  save_.step = 0;
  save_.how.quality = choices_.quality;
  save_.how.format = choices_.format;
  save_.how.discord = false;
  save_.typing = true;
  save_.from = clip_source();
  // Named after what happens in it.
  std::string name;
  int64_t most = 0;
  for (auto& h : e->s.highlights) {
    const int64_t both = std::min(h.end_ms, clip_.edit.out()) - std::max(h.start_ms, clip_.edit.in());
    if (both > most && !h.label.empty()) { most = both; name = h.label; }
  }
  const std::string who = shows_kda(e->stats) ? js(e->stats, "champion") : "";
  if (name.empty()) name = e->s.game_name.empty() ? "Clip" : e->s.game_name + " clip";
  else if (!who.empty()) name += ", " + who;
  save_.name.limit = 80;
  save_.name.hint = L"Name of the clip";
  save_.name.set(w(name));
  save_.name.select_all();
  SetTimer(hwnd_, TIMER_CREW_ANIM + 100, 500, nullptr);  // the blinking line in the name
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::close_save() {
  if (!save_.open) return;
  save_.open = false;
  save_.typing = false;
  if (save_.step >= 2) save_.step = 0;
  KillTimer(hwnd_, TIMER_CREW_ANIM + 100);
  wake();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::save_clip() {
  const Entry* e = match();
  if (!e) return;
  if (save_.progress) return toast(L"One clip is still being saved. This one can go right after it.");
  choices_.quality = save_.how.quality;
  choices_.format = save_.how.format;
  if (on_clip_choices) on_clip_choices(choices_);

  ClipSaving how = save_.how;
  if (how.discord) how.format = ClipFormat::Mp4;  // the one that plays right inside Discord
  const ClipOutput plan = save_plan();
  const fs::path dir = clips_folder();
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return toast(L"That folder can\u2019t be used. Pick another one with Change folder.");
  const std::wstring base = widen(file_name_for(narrow(save_.name.text))), ext = how.format == ClipFormat::Mkv ? L".mkv" : L".mp4";
  fs::path dst = dir / (base + ext);
  for (int i = 2; fs::exists(dst, ec); ++i) dst = dir / std::format(L"{} ({}){}", base, i, ext);

  RenderJob job;
  job.pieces = save_.from.pieces;
  job.out = plan;
  job.format = how.format;
  job.limit_bytes = how.discord ? kDiscordFreeBytes : 0;
  job.dst = dst;
  AudioPlan sound;
  if (plan.copy_video && !job.pieces.empty()) {
    for (auto& s : job.pieces[0].sounds) {
      if (how.format == ClipFormat::Mkv) {  // for editing: every sound as it was recorded
        sound.copy.push_back(s.track);
        sound.copy_titles.push_back(sound_name(s.kind));
      } else if (s.gain > 0) {
        sound.mix.push_back(s.track);
        sound.gain.push_back(s.gain);
        if (s.mono) sound.mono.push_back(s.track);
      }
    }
    sound.silent = sound.copy.empty() && sound.mix.empty();
  }
  std::string heard;
  for (auto& t : sound_tracks()) if (clip_.edit.parts()[0].mix.loud(t.kind) > 0) heard += (heard.empty() ? "" : " + ") + std::string(sound_name(t.kind));

  if (save_.full && !save_.from.small.empty()) return save_later(dst, narrow(save_.name.text).empty() ? "Clip" : narrow(save_.name.text), heard);

  save_.step = 1;
  save_.typing = false;
  save_.file = dst;
  save_.bytes = plan.bytes;
  save_.progress = std::make_shared<std::atomic<double>>(0.0);
  save_.cancel = std::make_shared<std::atomic<bool>>(false);
  auto progress = save_.progress;
  auto cancel = save_.cancel;
  const HWND hw = hwnd_;
  const fs::path folder = e->folder;
  const std::string label = narrow(save_.name.text).empty() ? "Clip" : narrow(save_.name.text);
  const int64_t a = clip_.edit.in(), b = clip_.edit.out();
  ++exporting_;
  background([=] {
    std::string err;
    RenderResult made;
    const ULONGLONG t0 = GetTickCount64();
    const bool ok = guarded("save clip", [&] {
      if (plan.copy_video) {
        const auto& p = job.pieces[0];
        if (!cut_with_audio(p.file, dst, p.from_ms, p.to_ms, sound, &err)) return false;
        std::error_code e2;
        made.bytes = (int64_t)fs::file_size(dst, e2);
        made.encoder = "copy";
      } else if (!render_clip(job, [&] { return cancel->load(); }, [&](double p) { progress->store(p); }, &err, &made)) {
        return false;
      }
      return edit_session(folder / L"session.json", [&](Session& s) {
        if (!s.extra.contains("clips") || !s.extra["clips"].is_array()) s.extra["clips"] = json::array();
        s.extra["clips"].push_back({{"file", narrow(dst.wstring())}, {"start_ms", a}, {"end_ms", b}, {"label", label}, {"audio", heard}});
      });
    }, false);
    if (ok) log_info("clip saved: {} ({}, {}x{}, {} fps, {} bytes, {:.1f} s to make)", narrow(dst.filename().wstring()), made.encoder, plan.width, plan.height, plan.fps, made.bytes, (double)(GetTickCount64() - t0) / 1000);
    else if (!cancel->load()) log_warn("clip not saved: {}", err);
    auto* done = new ClipDone{ok, cancel->load(), made.bytes, widen(err)};
    if (!PostMessageW(hw, WM_CLIP_SAVED, 0, reinterpret_cast<LPARAM>(done))) delete done;
  });
}

void LibraryWindow::saved_clip(const ClipDone& d) {
  --exporting_;
  save_.progress.reset();
  save_.cancel.reset();
  refresh();
  if (d.ok) {
    save_.bytes = d.bytes;
    if (save_.open && save_.step == 1) save_.step = 2;
    else toast(L"Clip saved: " + save_.file.filename().wstring());
  } else if (d.stopped) {
    save_.step = 0;
    if (!save_.open) toast(L"Clip not saved");
  } else {
    save_.step = 0;
    toast(L"Couldn\u2019t save the clip" + (d.why.empty() ? L"" : L": " + d.why));
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

bool LibraryWindow::save_click(int id, int arg) {
  if (!save_.open) return false;
  switch (id) {
    case H_SAVE_DISCORD: save_.how.discord = !save_.how.discord; break;
    case H_SAVE_QUALITY:
      save_.how.discord = false;
      save_.how.quality = (ClipQuality)arg;
      break;
    case H_SAVE_FORMAT:
      save_.how.discord = false;
      save_.how.format = (ClipFormat)arg;
      break;
    case H_SAVE_FOLDER: {
      std::error_code ec;
      fs::create_directories(clips_folder(), ec);  // so the window opens in it
      if (const auto d = choose_clip_folder(hwnd_, clips_folder().wstring()); !d.empty()) {
        choices_.dir = d;
        if (on_clip_choices) on_clip_choices(choices_);
      }
      break;
    }
    case H_SAVE_FULL: save_.full = !save_.full; break;
    case H_WAIT_NOW: make_waiting(save_.waiting); break;
    case H_SAVE_GO: save_clip(); break;
    case H_SAVE_STOP: if (save_.cancel) *save_.cancel = true; break;
    case H_SAVE_CLOSE: {
      const bool done = save_.step >= 2;
      close_save();
      if (done) stop_clip_mode();
      break;
    }
    case H_SAVE_COPY: toast(copy_file(hwnd_, save_.file) ? L"Copied. Press Ctrl+V in Discord" : L"Couldn\u2019t copy it. Try Show in folder."); break;
    case H_SAVE_SHOW: ShellExecuteW(hwnd_, L"open", L"explorer.exe", (L"/select,\"" + save_.file.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); break;
    case H_SAVE_SHARE:
      if (const Entry* e = match(); e && e->s.extra.contains("clips") && e->s.extra["clips"].is_array()) {
        const auto& l = e->s.extra["clips"];
        for (int i = (int)l.size() - 1; i >= 0; --i)
          if (js(l[(size_t)i], "file") == narrow(save_.file.wstring())) {
            close_save();
            stop_clip_mode();
            share_clip(i);
            break;
          }
      }
      break;
    default: break;
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
  return true;
}

bool LibraryWindow::save_key(WPARAM k) {
  if (!save_.open) return false;
  bool changed = false;
  if (k == VK_ESCAPE) close_save();
  else if (k == VK_RETURN && save_.step == 0) save_clip();
  else if (save_.typing && save_.step == 0) save_.name.key(hwnd_, k, &changed);
  InvalidateRect(hwnd_, nullptr, FALSE);
  return true;
}

// ---------------------------------------------------------------- drawing

void LibraryWindow::paint_save() {
  const float W = cv_.width(), H = cv_.height();
  cv_.fill({0, 0, W, H}, 0x04030A, 0.72f);
  cv_.hit({0, 0, W, H}, H_NONE);
  const int64_t len = clip_.edit.out() - clip_.edit.in();
  const std::wstring dir = clips_folder().wstring();
  const float sw = std::min(640.f, W - 40);
  auto button = [&](D2D1_RECT_F r, const std::wstring& t, int id, bool main = false) {
    const bool hov = hover_id_ == id;
    if (main) cv_.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.9f, 12);
    else {
      cv_.fill(r, hov ? 0x2A2550 : kPanel2, 1, 12);
      cv_.stroke(r, 0xFFFFFF, hov ? 0.28f : 0.12f, 12);
    }
    cv_.text(t, r, 14, main ? kNight : kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(r, id);
  };
  auto bw = [&](const std::wstring& t) { return cv_.text_width(t, 14, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 34; };
  auto sheet = [&](float h) {
    const D2D1_RECT_F r{(W - sw) / 2, std::max(8.f, (H - h) / 2), (W + sw) / 2, std::max(8.f, (H - h) / 2) + h};
    cv_.fill(r, kPanel, 1, 18);
    cv_.stroke(r, 0xFFFFFF, 0.13f, 18);
    return r;
  };

  if (save_.step > 0) {  // on its way, or done
    const bool done = save_.step == 2, wait = save_.step == 3;
    std::vector<std::vector<std::pair<std::wstring, int>>> rows;
    if (wait) rows = {{{L"OK", H_SAVE_CLOSE}, {L"Save it now in low quality", H_WAIT_NOW}}};
    else if (!done) rows = {{{L"Keep watching", H_SAVE_CLOSE}, {L"Stop", H_SAVE_STOP}}};
    else {
      std::vector<std::pair<std::wstring, int>> more;
      if (hub_ && crew().configured) more.push_back({L"Share with the crew", H_SAVE_SHARE});
      more.push_back({L"Show in folder", H_SAVE_SHOW});
      more.push_back({L"Close", H_SAVE_CLOSE});
      rows = {{{L"Copy, then paste in Discord", H_SAVE_COPY}}, more};
    }
    const D2D1_RECT_F s = sheet(done ? 276 : wait ? 236 : 226);
    const float x = s.left + 32, x1 = s.right - 32;
    float y = s.top + 28;
    cv_.text(done ? L"Your clip is ready" : wait ? L"Your clip is on its way" : L"Saving your clip", {x, y, x1, y + 32}, 23, kText, 1, DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    y += 42;
    if (wait) {
      std::wstring how = L"Being made now";
      if (const Entry* e = match()) for (auto& q : waiting_in(e->s)) if (js(q, "id") == save_.waiting && !making_waiting_) how = wait_text(q);
      if (clip_.demo) how = L"Waiting for " + small_names() + L" to say yes";
      cv_.text(how, {x, y, x1, y + 24}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
      y += 28;
      for (int i = 0; i < 2; ++i)
        cv_.text(i ? L"You can close this and keep playing. It waits with your other clips of this match." : L"The clip is made by itself as soon as everything is here.", {x - 10, y + 21.f * (float)i, x1 + 10, y + 21.f * (float)i + 21}, 13.5f, kSoft, 1,
                 DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
      y += 62;
    } else {
    cv_.text(save_.file.stem().wstring() + L", " + w(format_duration(len)) + (done ? L", " : L", about ") + megabytes(save_.bytes), {x, y, x1, y + 24}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    y += 24;
    cv_.text((done ? L"Saved in " : L"Going to ") + save_.file.parent_path().wstring(), {x, y, x1, y + 22}, 13.5f, kSoft, 1, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    y += 40;
    }
    if (!done && !wait) {
      const double part = save_.progress ? std::clamp(save_.progress->load(), 0.0, 1.0) : 0;
      cv_.fill({x, y, x1, y + 8}, 0x0A0818, 1, 4);
      if (part > 0) cv_.hgrad({x, y, x + std::max(8.f, (x1 - x) * (float)part), y + 8}, kCyan, kViolet, 1, 4);
      y += 26;
    }
    for (auto& row : rows) {
      float all = -10;
      for (auto& [t, id] : row) all += bw(t) + 10;
      float bx = (s.left + s.right - all) / 2;
      for (auto& [t, id] : row) {
        const float b = bw(t);
        button({bx, y, bx + b, y + 42}, t, id, id == H_SAVE_COPY);
        bx += b + 10;
      }
      y += 52;
    }
    return;
  }

  const ClipOutput plan = save_plan();
  const bool disc = save_.how.discord;
  const auto small = small_parts();
  const D2D1_RECT_F s = sheet(small.empty() ? 520.f : 584.f);
  const float x = s.left + 26, x1 = s.right - 26;
  float y = s.top + 22;

  // The picture in the middle of it, and its name.
  const D2D1_RECT_F pic{x, y, x + 152, y + 85.5f};
  cv_.fill(pic, 0x0A0818, 1, 9);
  const int64_t mid = (clip_.edit.in() + clip_.edit.out()) / 2;
  const Source src = source_of(angle_id_, mid);
  if (const auto f = frames_.at(src.file, mid - src.start_ms)) cv_.pixels(f->id, f->w, f->h, f->bgra.data(), pic, 9);
  else if (const Entry* e = match()) cv_.picture(thumb_of(e->folder, e->s), pic, 9);
  cv_.text(L"Save clip", {pic.right + 18, y - 4, x1, y + 28}, 22, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
  save_.name.paint(cv_, {pic.right + 18, y + 42, x1, y + 84}, save_.typing, GetTickCount64() / 500 % 2 == 0);
  cv_.hit({pic.right + 18, y + 42, x1, y + 84}, H_SAVE_NAME);
  y += 102;

  // For Discord: one press, and everything else is decided.
  const D2D1_RECT_F d{x, y, x1, y + 62};
  const bool dh = hover_id_ == H_SAVE_DISCORD;
  cv_.fill(d, kDiscord, disc ? 1.f : dh ? 0.42f : 0.3f, 12);
  cv_.stroke(d, disc ? 0xFFFFFF : kDiscord, disc ? 0.85f : 0.9f, 12, disc ? 2.f : 1.5f);
  const D2D1_RECT_F logo{x + 12, y + 11, x + 52, y + 51};
  cv_.fill(logo, 0xFFFFFF, 1, 10);
  {
    static const auto face = svg_path("M33.8 14.6C31.9 13.8 29.9 13.3 27.9 13L27.1 14.6C25 14.3 23 14.3 20.9 14.6L20.1 13C18.1 13.3 16.1 13.9 14.2 14.6C10.5 20.1 9.500 25.500 10 30.800C12.200 32.400 14.600 33.600 17.200 34.400L18.700 31.900L16.400 30.800L17 30.300C21.400 32.400 26.600 32.400 31 30.300L31.600 30.800L29.300 31.900L30.800 34.400C33.400 33.600 35.800 32.400 38 30.800C38.600 24.600 37 19.300 33.800 14.600Z");
    D2D1_MATRIX_3X2_F was;
    cv_.rt()->GetTransform(&was);
    cv_.rt()->SetTransform(D2D1::Matrix3x2F::Scale(40.f / 48, 40.f / 48) * D2D1::Matrix3x2F::Translation(logo.left, logo.top) * was);
    if (face) cv_.rt()->FillGeometry(face.Get(), cv_.brush(kDiscord, 1));
    for (float ex : {19.3f, 28.7f}) cv_.rt()->FillEllipse({{ex, 24.7f}, 2.5f, 2.8f}, cv_.brush(0xFFFFFF, 1));
    cv_.rt()->SetTransform(was);
  }
  cv_.text(L"For Discord", {logo.right + 14, y + 9, x1 - 100, y + 32}, 16, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(L"Fits the free 20 MB limit, with the best picture that allows", {logo.right + 14, y + 31, x1 - 90, y + 52}, 13, disc ? 0xFFFFFF : 0xD5D2EA);
  cv_.text(disc ? L"Chosen" : L"Choose", {x1 - 90, y, x1 - 18, y + 62}, 14, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
  cv_.hit(d, H_SAVE_DISCORD);
  y += 76;

  auto options = [&](const wchar_t* title, int id, int now, const std::vector<std::pair<std::wstring, std::wstring>>& l, const std::vector<float>& share) {
    const float a = disc ? 0.45f : 1.f;
    cv_.text(title, {x, y, x1, y + 20}, 13.5f, kSoft, a, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    y += 25;
    float bx = x;
    const float room = x1 - x - 8 * (float)(l.size() - 1);
    for (int i = 0; i < (int)l.size(); ++i) {
      const float bw2 = room * share[(size_t)i];
      const D2D1_RECT_F b{bx, y, bx + bw2, y + 54};
      const bool on = i == now, hov = hover_id_ == id && hover_arg_ == i;
      cv_.fill(b, on ? 0x17364A : hov ? 0x2A2550 : kPanel2, on ? 1.f : a, 11);
      cv_.stroke(b, on ? kCyan : 0xFFFFFF, on ? 0.95f : 0.1f, 11, on ? 2.f : 1.f);
      cv_.text(l[(size_t)i].first, {b.left + 13, y + 7, b.right - 6, y + 29}, 14.5f, kText, on ? 1.f : a, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      cv_.text(l[(size_t)i].second, {b.left + 13, y + 27, b.right - 6, y + 47}, 12.5f, kSoft, on ? 1.f : a);
      cv_.hit(b, id, i);
      bx += bw2 + 8;
    }
    y += 66;
  };
  std::vector<std::pair<std::wstring, std::wstring>> qs;
  for (auto [q, name] : {std::pair{ClipQuality::Original, L"Original"}, {ClipQuality::High, L"High"}, {ClipQuality::Medium, L"Medium"}, {ClipQuality::Small, L"Small"}}) {
    ClipSaving t = save_.how;
    t.discord = false;
    t.quality = q;
    const auto& f = save_.from;
    qs.push_back({name, look_of(plan_clip(t, len, f.w, f.h, f.fps, f.kbps, f.one))});
  }
  options(L"Quality", H_SAVE_QUALITY, disc ? -1 : (int)save_.how.quality, qs, {0.25f, 0.25f, 0.25f, 0.25f});
  options(L"Format", H_SAVE_FORMAT, disc ? 0 : (int)save_.how.format,
          {{L"MP4", L"Plays everywhere"}, {L"MP4 with AV1", L"Smaller, for newer devices"}, {L"MKV", L"For editing: each sound on its own"}}, {0.26f, 0.35f, 0.39f});

  // Friends' views are here as small copies: get those seconds the way they were recorded.
  if (!small.empty()) {
    int64_t bytes = 0, ms = 0;
    bool all_there = true;
    for (auto& q : small) bytes += q.bytes, ms += q.to_ms - q.from_ms, all_there &= q.there;
    const D2D1_RECT_F b{x, y, x1, y + 52};
    const bool hov = hover_id_ == H_SAVE_FULL;
    cv_.fill(b, hov ? 0x2A2550 : kPanel2, 1, 11);
    const D2D1_RECT_F k{x + 14, y + 15, x + 36, y + 37};
    cv_.fill(k, save_.full ? kCyan : 0x0A0818, 1, 6);
    if (!save_.full) cv_.stroke(k, 0xFFFFFF, 0.35f, 6, 1.5f);
    else {
      cv_.line({k.left + 5, k.top + 11.5f}, {k.left + 9.5f, k.top + 16}, kNight, 1, 2.6f);
      cv_.line({k.left + 9.5f, k.top + 16}, {k.left + 17, k.top + 6.5f}, kNight, 1, 2.6f);
    }
    cv_.text(L"Get " + small_names() + L" in full quality first", {x + 50, y + 6, x1 - 8, y + 28}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    const std::wstring what = all_there ? L"It\u2019s on the crew\u2019s server already, " + megabytes(bytes)
                                        : std::format(L"Only the {} seconds in this clip, about {}", (int)((ms + 500) / 1000), megabytes(bytes));
    cv_.text(what + L". Without it: the low quality copy.", {x + 50, y + 26, x1 - 8, y + 46}, 12.5f, kSoft);
    cv_.hit(b, H_SAVE_FULL);
    y += 64;
  }

  // Where it goes.
  const std::wstring change = L"Change folder";
  const float cw = bw(change);
  cv_.fill({x, y, x1, y + 50}, 0x0A0818, 0.7f, 11);
  cv_.text(L"Save to", {x + 14, y + 5, x1 - cw - 16, y + 25}, 13, kSoft);
  cv_.text(dir, {x + 14, y + 23, x1 - cw - 16, y + 45}, 14, kText);
  button({x1 - cw - 6, y + 6, x1 - 6, y + 44}, change, H_SAVE_FOLDER);
  y += 64;

  // How large it gets.
  static constexpr const wchar_t* kNotes[] = {L"", L"It will look a little softer than the original.", L"It will look soft. A shorter clip looks much better.",
                                              L"It will look very blurry. Try to keep it under 3 minutes for Discord."};
  std::wstring note = disc ? kNotes[std::clamp(plan.softness, 0, 3)] : L"";
  UINT32 note_c = kWarn;
  if (plan.copy_video) note = L"Not encoded again, so it can start up to 2 seconds earlier.", note_c = kSoft;
  const float gw = bw(L"Save") + 16, nw = bw(L"Cancel");
  button({x1 - gw, y + 2, x1, y + 44}, L"Save", H_SAVE_GO, true);
  button({x1 - gw - 8 - nw, y + 2, x1 - gw - 8, y + 44}, L"Cancel", H_SAVE_CLOSE);
  const float tr = x1 - gw - nw - 24;
  const std::wstring size = L"About " + megabytes(plan.bytes);
  const float szw = cv_.text_width(size, 15, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  const float ty = note.empty() && !disc ? y + 12 : y + 1;
  cv_.text(size, {x, ty, x + szw + 4, ty + 22}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  cv_.text(L", " + w(format_duration(len)) + L" long, " + look_of(plan), {x + szw + 1, ty, tr, ty + 22}, 14, kSoft);
  if (disc) {
    cv_.fill({x, y + 27, tr - 10, y + 32}, 0x0A0818, 1, 2.5f);
    cv_.hgrad({x, y + 27, x + (tr - 10 - x) * (float)std::min(1.0, (double)plan.bytes / (double)kDiscordFreeBytes), y + 32}, kCyan, kViolet, 1, 2.5f);
  }
  if (!note.empty()) cv_.text(note, {x, y + (disc ? 34.f : 23.f), tr, y + (disc ? 52.f : 43.f)}, 12.5f, note_c);
}

void LibraryWindow::show_save_window(int step, bool discord) {
  if (!clip_.on) start_clip_mode();
  full_ = full_demo_ = false;
  open_save();
  save_.typing = false;
  save_.how.discord = discord;
  save_.step = step;
  if (step) {
    save_.file = fs::path(L"D:\\Lobby Tapes\\Clips") / (widen(file_name_for(narrow(save_.name.text))) + L".mp4");
    save_.bytes = save_plan().bytes;
    save_.progress = step == 1 ? std::make_shared<std::atomic<double>>(0.62) : nullptr;
  }
  hover_id_ = 0;
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void LibraryWindow::hide_clip_editor() {
  save_.progress.reset();
  save_.step = 0;
  close_save();
  full_ = full_demo_ = false;
  scrub_ = -1;
  stop_clip_mode();
  clip_.demo = false;
}

}  // namespace gl::ui
