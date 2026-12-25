// The self-test of the clip editor: everything a player does with it, in the real window, with real clicks and keys.
#include "ui/look.h"
#include "ui/library.h"
#include "ui/library_parts.h"
#include <mmsystem.h>
#include <cmath>
#include <format>
#include "gl/log.h"
#include "gl/util.h"
#include "../muxer.h"

namespace gl::ui {
extern bool g_lab_wait;

namespace {

void let_run(int ms, const std::function<bool()>& done = nullptr) {
  const ULONGLONG end = GetTickCount64() + (ULONGLONG)ms;
  // One at a time: a slow PC can have the next tick waiting already when this one is drawn.
  for (MSG m; GetTickCount64() < end;) {
    if (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    else Sleep(8);
    if (done && done()) return;
  }
}

// Which picture of the test recording is on the screen there: eight upright bars count them in twos.
int picture_on_screen(HWND hwnd, D2D1_RECT_F at, float scale) {
  POINT o{(LONG)(at.left * scale), (LONG)((at.top + at.bottom) / 2 * scale)};
  ClientToScreen(hwnd, &o);
  const float w = (at.right - at.left) * scale;
  const HDC screen = GetDC(nullptr);
  int n = 0;
  for (int i = 0; i < 8; ++i) if (GetGValue(GetPixel(screen, o.x + (int)(w * (i + 0.5f) / 8), o.y)) > 130) n |= 1 << i;
  ReleaseDC(nullptr, screen);
  return n;
}

// How bright the middle of that is on the screen now.
int light_on_screen(HWND h) {
  RECT rc;
  GetClientRect(h, &rc);
  const int w = std::min<int>(rc.right, 640);
  if (w < 8) return -1;
  POINT o{(rc.right - w) / 2, rc.bottom / 2};
  ClientToScreen(h, &o);
  BITMAPINFO bi{};
  bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -1, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
  uint32_t* px = nullptr;
  const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
  const HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&px), nullptr, 0);
  int sum = 0;
  if (b) {
    const HGDIOBJ was = SelectObject(dc, b);
    BitBlt(dc, 0, 0, w, 1, screen, o.x, o.y, SRCCOPY);
    GdiFlush();
    for (int i = 0; i < w; ++i) sum += (px[i] >> 8) & 255;
    SelectObject(dc, was);
    DeleteObject(b);
  }
  DeleteDC(dc);
  ReleaseDC(nullptr, screen);
  return sum / w;
}

// Clicks and drags on what's drawn, the way a hand does.
struct Hand {
  HWND hwnd;
  Canvas& cv;
  float scale;
  void send(UINT m, float x, float y) const {
    SendMessageW(hwnd, m, m == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM((short)std::lround(x * scale), (short)std::lround(y * scale)));
  }
  D2D1_RECT_F box(int hit, int arg = 0) const {
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    for (auto& h : cv.hits()) if (h.id == hit && h.arg == arg) return h.r;
    return {};
  }
  bool press_on(int hit, int arg = 0) const {
    const auto r = box(hit, arg);
    if (r.right <= r.left) return false;
    send(WM_LBUTTONDOWN, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    send(WM_LBUTTONUP, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    return true;
  }
  void drag(D2D1_RECT_F r, float from, float to, int wait = 0) const {  // along it, 0..1, in small steps
    const float y = (r.top + r.bottom) / 2, w = r.right - r.left;
    send(WM_LBUTTONDOWN, r.left + w * from, y);
    for (int i = 1; i <= 12; ++i) {
      send(WM_MOUSEMOVE, r.left + w * (from + (to - from) * (float)i / 12), y);
      if (wait) let_run(wait);
    }
  }
  void drop(D2D1_RECT_F r, float at) const { send(WM_LBUTTONUP, r.left + (r.right - r.left) * at, (r.top + r.bottom) / 2); }
};

}  // namespace

void LibraryWindow::try_clipping(const std::string& id, const fs::path& clips, bool h264, const std::function<void(bool, const std::string&, bool)>& check) {
  trying_ = true;  // no message that waits for a click
  SetWindowPos(hwnd_, HWND_TOP, 20, 20, 1240, 820, SWP_SHOWWINDOW);
  choices_ = {clips.wstring(), ClipQuality::High, ClipFormat::Mp4};
  open_match(id);
  let_run(200);
  const Entry* e = match();
  if (!e) return check(false, "clip editor: the test recording opens", true);
  const int64_t dur = e->s.duration_ms();
  const float scale = (float)GetDpiForWindow(hwnd_) / 96.f;

  const Hand hand{hwnd_, cv_, scale};
  auto box = [&](int hit, int arg = 0) { return hand.box(hit, arg); };
  auto press_on = [&](int hit, int arg = 0) { return hand.press_on(hit, arg); };
  auto key = [&](WPARAM k) { SendMessageW(hwnd_, WM_KEYDOWN, k, 0); };
  auto drag = [&](D2D1_RECT_F r, float from, float to, int wait = 0) { hand.drag(r, from, to, wait); };
  auto drop = [&](D2D1_RECT_F r, float at) { hand.drop(r, at); };

  // The timeline can be dragged, on the ordinary page too: the picture follows while you do.
  const auto line = box(H_TIMELINE);
  drag(line, 0.1f, 0.4f, 60);
  const int64_t held = pos_ms();
  const bool video = player_.is_open();
  int shown = -1;
  const int want = (int)(dur * 0.4 * 60 / 1000);
  if (video) let_run(2500, [&] { return std::abs((shown = picture_on_screen(hwnd_, video_, scale)) - want) <= 4; });
  drop(line, 0.4f);
  const bool goes_on = player_.wants_play();  // at once
  let_run(200);
  if (video && goes_on) let_run(5000, [&] { return player_.playing(); });  // a slow PC may still be opening its first video
  check(std::llabs(held - (int64_t)(dur * 0.4)) < 60, std::format("dragging the timeline moves the playhead ({} ms, meant {})", held, (int64_t)(dur * 0.4)), true);
  if (!video) check(false, "clip editor: this PC can't play the test video, so playing isn't tested", false);
  else {
    check(std::abs(shown - want) <= 4, std::format("and the picture follows while it's held (picture {}, meant {})", shown, want), false);
    check(goes_on && player_.playing(), "and it plays on when it's let go", true);
    player_.pause();
    go_to((int64_t)(dur * 0.4));
    let_run(300);
  }

  // A clip: where it starts and ends, with the keys, the buttons and by hand.
  if (!press_on(H_CLIP_MODE) || !clip_.on) return check(false, "clip editor: it opens", true);
  let_run(300);
  auto& ed = clip_.edit;
  const auto l2 = box(H_TIMELINE);
  auto at = [&](float part) { drag(l2, 0.02f, part); };  // the playhead there, with the mouse still down: also works without a video
  at(0.2f);
  key('I');
  drop(l2, 0.2f);
  at(0.8f);
  key('O');
  drop(l2, 0.8f);
  if (video) { player_.pause(); let_run(200); }
  const bool set = std::llabs(ed.in() - dur / 5) < 80 && std::llabs(ed.out() - dur * 4 / 5) < 80;
  check(set, std::format("Set in and Set out take the moment you're at ({} to {} ms)", ed.in(), ed.out()), true);
  const int64_t in0 = ed.in();
  const auto grip = box(H_CLIP_IN);
  const float gx = (grip.left + grip.right) / 2, gy = (grip.top + grip.bottom) / 2, per = (clip_.strip.right - clip_.strip.left) / (float)(clip_.to - clip_.from);
  hand.send(WM_LBUTTONDOWN, gx, gy);
  for (int i = 1; i <= 8; ++i) hand.send(WM_MOUSEMOVE, clip_.strip.left + (float)(in0 + 60 * i - clip_.from) * per, gy);
  hand.send(WM_LBUTTONUP, clip_.strip.left + (float)(in0 + 480 - clip_.from) * per, gy);
  const int64_t in1 = ed.in();
  press_on(H_UNDO);
  check(std::llabs(in1 - in0 - 480) < 30 && ed.in() == in0, std::format("the start can be dragged, and Undo puts it back ({} ms, {} ms, {} ms)", in0, in1, ed.in()), true);
  if (video) { player_.pause(); let_run(100); }

  // The mixer.
  const auto fader = box(H_FADER, (int)ClipSound::Discord);
  const float fx = (fader.left + fader.right) / 2;
  hand.send(WM_LBUTTONDOWN, fx, clip_.upright ? fader.top + 12 : (fader.top + fader.bottom) / 2);
  hand.send(WM_MOUSEMOVE, clip_.upright ? fx : fader.left + 1, clip_.upright ? fader.bottom - 1 : (fader.top + fader.bottom) / 2);
  hand.send(WM_LBUTTONUP, clip_.upright ? fx : fader.left + 1, clip_.upright ? fader.bottom - 1 : (fader.top + fader.bottom) / 2);
  const float discord = ed.mix(0).volume[(size_t)ClipSound::Discord];
  press_on(H_MUTE, (int)ClipSound::Game);
  const bool muted = ed.mix(0).muted[(size_t)ClipSound::Game];
  press_on(H_MUTE, (int)ClipSound::Game);
  check(discord == 0 && muted && !ed.mix(0).muted[(size_t)ClipSound::Game], std::format("the sliders and speakers of the mixer work (Discord at {:.0f}%)", discord * 100), true);

  // Watch it before it's saved: it stops at the end by itself.
  if (video) {
    press_on(H_CLIP_PREVIEW);
    let_run(5000, [&] { return player_.playing() && !player_.seeking(); });  // a slow PC needs a moment
    const bool on = clip_.preview && player_.playing();
    float game = 0, disc = 0;
    let_run(500, [&] {
      const auto lv = clip_.sound->levels();
      for (auto& t : sound_tracks()) if ((size_t)t.track < lv.size()) {
        if (t.kind == ClipSound::Game) game = std::max(game, lv[(size_t)t.track]);
        if (t.kind == ClipSound::Discord) disc = std::max(disc, lv[(size_t)t.track]);
      }
      return false;
    });
    let_run((int)(ed.out() - ed.in()) + 3000, [&] { return !clip_.preview; });
    const int64_t end = pos_ms();
    check(on && !player_.playing() && std::llabs(end - ed.out()) < 250, std::format("the preview plays the clip and stops at its end ({} ms, meant {})", end, ed.out()), true);
    if (!waveOutGetNumDevs()) check(false, "clip editor: this PC has no speakers, so what the preview sounds like isn't tested", false);
    else check(game > 0.1f && disc < 0.01f, std::format("and it sounds like the mixer says (game {:.2f}, Discord {:.2f})", game, disc), true);
  }

  // Full screen: the whole monitor, and what lies over the video goes away by itself.
  RECT before, now;
  GetWindowRect(hwnd_, &before);
  key('F');
  let_run(600);
  MONITORINFO mi{};
  mi.cbSize = sizeof mi;
  GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
  GetWindowRect(hwnd_, &now);
  const bool whole = EqualRect(&now, &mi.rcMonitor), over = bar_ && IsWindowVisible(bar_);
  let_run(5000, [&] { return bar_a_ <= 0; });
  const bool gone = !IsWindowVisible(bar_);
  key(VK_SHIFT);  // touching anything brings it back
  let_run(2000, [&] { return IsWindowVisible(bar_) && bar_a_ > 0.9f; });
  const bool back = IsWindowVisible(bar_) && bar_a_ > 0.9f;
  key(VK_ESCAPE);
  let_run(300);
  GetWindowRect(hwnd_, &now);
  check(whole && over && gone && back, std::format("full screen fills the monitor, and the buttons go away and come back (fills {}, there {}, gone {}, back {})", whole, over, gone, back), true);
  check(!full_ && clip_.on && EqualRect(&now, &before), "Esc leaves full screen, and the window is where it was", true);

  // And save it, under a name typed in.
  press_on(H_CLIP_SAVE);
  for (wchar_t c : std::wstring(L"Nice: one?")) SendMessageW(hwnd_, WM_CHAR, c, 0);
  press_on(H_SAVE_QUALITY, (int)ClipQuality::Small);
  if (!h264) press_on(H_SAVE_FORMAT, (int)ClipFormat::Mp4Av1);  // what this PC can't make isn't tested
  const int64_t len = ed.out() - ed.in();
  press_on(H_SAVE_GO);
  const bool started = save_.step == 1;
  let_run(45'000, [&] { return save_.step != 1; });
  const fs::path file = clips / L"Nice one.mp4";
  const auto info = probe(file);
  const auto s = load_session(fs::path(match() ? match()->folder : L"") / L"session.json");
  const auto& list = s && s->extra.contains("clips") ? s->extra["clips"] : nlohmann::json::array();
  check(started && save_.step == 2 && info && std::llabs(info->duration_ms - len) < 80 && info->fps == 30,
        std::format("Save makes the clip, with its name ({} ms, meant {}, {} fps)", info ? info->duration_ms : 0, len, info ? info->fps : 0), true);
  check(list.size() == 1 && js(list[0], "file") == narrow(file.wstring()) && js(list[0], "label") == "Nice: one?", "and it's in the list next to the recording", true);
  press_on(H_SAVE_CLOSE);
  check(!save_.open && !clip_.on, "and then you're back at the recording", true);
  go(Page::Home);
}

// The same with a friend who was there: cut to their view and back, each part with its own sound, watch it, save it.
void LibraryWindow::try_crew_clipping(const std::string& id, const fs::path& clips, bool h264, const std::function<void()>& original_comes, const std::function<void(bool, const std::string&, bool)>& check) {
  trying_ = true;
  SetWindowPos(hwnd_, HWND_TOP, 20, 20, 1240, 820, SWP_SHOWWINDOW);
  choices_ = {clips.wstring(), ClipQuality::High, h264 ? ClipFormat::Mp4 : ClipFormat::Mp4Av1};
  open_match(id);
  let_run(200);
  const Hand hand{hwnd_, cv_, (float)GetDpiForWindow(hwnd_) / 96.f};
  const auto all = faces();
  if (all.size() != 2) return check(false, std::format("crew clip: a friend's view next to yours ({} views)", all.size()), true);
  const std::string friends = all[1].who;
  start_multicam();
  const bool video = player_.is_open();
  if (video) let_run(4000, [&] { return !cams_.empty() && cams_[0].p && cams_[0].p->playing(); });
  if (video && !cams_.empty() && cams_[0].p && cams_[0].p->playing()) {
    // Next to each other the videos have to stay on the screen, also with a theme's picture moving behind the page. The test
    // recording is never darker than grey: black is a flash. The last time is how it was up to build 223, to compare.
    if (GetEnvironmentVariableW(L"LOBBYTAPES_LAB", nullptr, 0)) {
      struct Way { const char* name; bool picture, layered, wait, again, alone; };
      for (const Way& w : {Way{"as it is, no picture", 0, 0, 0, 0, 0}, {"picture", 1, 0, 0, 0, 0}, {"picture, layered videos", 1, 1, 0, 0, 0}, {"no picture, layered videos", 0, 1, 0, 0, 0}, {"picture, waits for the screen", 1, 0, 1, 0, 0},
                           {"picture, videos drawn again after it", 1, 0, 0, 1, 0}, {"picture, one video", 1, 0, 0, 0, 1}, {"picture, one layered video", 1, 1, 0, 0, 1}, {"picture, layered, again", 1, 1, 0, 0, 0}}) {
        Palette p = palette();
        p.glass = w.picture;
        set_palette(p);
        g_lab_wait = w.wait;
        play_from(0);
        let_run(700);
        std::vector<VideoPlayer*> v{&player_};
        if (!cams_.empty() && cams_[0].p) v.push_back(cams_[0].p.get());
        for (auto* q : v)
          if (q->window()) {
            const LONG_PTR ex = GetWindowLongPtrW(q->window(), GWL_EXSTYLE);
            SetWindowLongPtrW(q->window(), GWL_EXSTYLE, w.layered ? ex | WS_EX_LAYERED : ex & ~WS_EX_LAYERED);
            if (w.layered) SetLayeredWindowAttributes(q->window(), 0, 255, LWA_ALPHA);
            q->repaint();
          }
        if (w.alone && v.size() > 1) v[1]->place({}), v.pop_back();
        let_run(500);
        int n[2]{}, d[2]{}, low[2]{255, 255}, high[2]{};
        ULONGLONG moved = 0;
        const int64_t from = player_.position_ms();
        let_run(2500, [&] {
          const ULONGLONG t = GetTickCount64();
          if (w.picture && t - moved > 32) { moved = t; cv_.picture_soon(); UpdateWindow(hwnd_); if (w.again) for (auto* q : v) q->repaint(); }
          for (size_t i = 0; i < v.size(); ++i) { const int l = light_on_screen(v[i]->window()); ++n[i], d[i] += l < 25, low[i] = std::min(low[i], l), high[i] = std::max(high[i], l); }
          return false;
        });
        check(false, std::format("LAB {}: big black {} of {} (light {}..{}), small {} of {} ({}..{}), played {} ms", w.name, d[0], n[0], low[0], high[0], d[1], n[1], low[1], high[1], player_.position_ms() - from), false);
      }
      g_lab_wait = false;
      Palette p = palette(); p.glass = false; set_palette(p);
    }
    int looks[3]{}, dark[3]{};
    for (int way = 0; way < 3; ++way) {
      if (way == 1) { Palette p = palette(); p.glass = true; set_palette(p); }
      if (way == 2) { Palette p = palette(); p.glass = false; set_palette(p); }
      play_from(0);
      let_run(900);
      ULONGLONG moved = 0, lifted = 0;
      let_run(1800, [&] {
        const ULONGLONG t = GetTickCount64();
        if (way == 1 && t - moved > 32) moved = t, cv_.picture_soon();
        if (way == 2 && t - lifted > 99) {
          lifted = t;
          for (VideoPlayer* p : {&player_, cams_.empty() ? nullptr : cams_[0].p.get()})
            if (p && p->window()) SetWindowPos(p->window(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW), p->repaint();
        }
        for (VideoPlayer* p : {&player_, cams_.empty() ? nullptr : cams_[0].p.get()})
          if (p && p->window()) ++looks[way], dark[way] += light_on_screen(p->window()) < 25;
        return false;
      });
    }
    const bool shown = looks[0] > 40 && dark[0] < looks[0] / 2;  // a PC that can't show them at all has nothing to flash
    check(shown && dark[0] == 0 && dark[1] == 0,
          std::format("multicam: the videos next to each other don't flash (black {} of {} times, {} of {} with a moving picture; the old way {} of {})", dark[0], looks[0], dark[1], looks[1], dark[2], looks[2]), shown);
  }
  if (video) player_.pause();
  start_clip_mode();
  auto& ed = clip_.edit;
  ed.drag_out(4500);
  ed.drag_in(500);
  fit_strip();
  const bool kept = multicam_ && crew_clip();
  if (!video) scrub_ = 2000;  // no video to move: only the playhead
  go_to(2000);
  let_run(500);
  hand.press_on(H_CUT_TO, 1);
  let_run(400);
  const bool theirs = ed.parts().size() == 2 && ed.parts()[1].who == friends && (!video || owner_of(angle_id_) == friends);
  const int64_t cut_at = ed.parts().back().at_ms;
  // Their part: without Discord. The parts around it keep their own sound.
  hand.press_on(H_MUTE, (int)ClipSound::Discord);
  if (!video) scrub_ = 3000;
  go_to(3000);
  let_run(500);
  hand.press_on(H_CUT_TO, 0);
  let_run(400);
  scrub_ = -1;
  const auto& parts = ed.parts();
  check(kept && theirs && parts.size() == 3 && parts[2].who.empty(), std::format("crew clip: a click on a friend cuts to their view, and back ({} parts, the first cut at {} ms)", parts.size(), cut_at), true);
  if (parts.size() != 3) return;
  check(parts[1].mix.muted[(size_t)ClipSound::Discord] && !parts[0].mix.muted[(size_t)ClipSound::Discord] && !parts[2].mix.muted[(size_t)ClipSound::Discord] && ed.mix(2) == ClipMix{},
        "and every part has its own sound, the new one starting at 100%", true);

  // A cut can be moved, and undone.
  const auto strip = clip_.strip;
  auto part_of = [&](int64_t t) { return (float)(t - clip_.from) / (float)(clip_.to - clip_.from); };
  const int64_t was = parts[1].at_ms;
  hand.box(H_STRIP);
  hand.drag(strip, part_of(was), part_of(was + 400));
  hand.drop(strip, part_of(was + 400));
  const int64_t moved = ed.parts()[1].at_ms;
  hand.press_on(H_UNDO);
  check(std::llabs(moved - was - 400) < 80 && ed.parts()[1].at_ms == was, std::format("a cut can be dragged, and Undo puts it back ({} ms, {} ms, {} ms)", was, moved, ed.parts()[1].at_ms), true);

  if (video) {
    if (player_.is_open()) player_.pause();
    let_run(300);
    hand.press_on(H_CLIP_PREVIEW);
    let_run(5000, [&] { return player_.playing() && !player_.seeking(); });
    int64_t to_them = -1, back = -1, last = pos_ms(), step_back = 0;
    int turns = 0;
    std::string on = owner_of(angle_id_);
    let_run(12'000, [&] {
      const int64_t t = pos_ms();
      step_back = std::max(step_back, last - t);
      last = t;
      if (const auto now = owner_of(angle_id_); now != on) {
        ++turns;
        (now.empty() ? back : to_them) = t;
        on = now;
      }
      return !clip_.preview;
    });
    check(turns == 2 && std::llabs(to_them - ed.parts()[1].at_ms) < 300 && std::llabs(back - ed.parts()[2].at_ms) < 300 && std::llabs(last - ed.out()) < 300,
          std::format("the preview changes views at the cuts ({} times, at {} and {} ms, meant {} and {}, ends at {} ms, at most {} ms back)", turns, to_them, back, ed.parts()[1].at_ms, ed.parts()[2].at_ms, last,
                      step_back),
          true);
  } else check(false, "crew clip: this PC can't play the test videos, so the preview isn't tested", false);

  hand.press_on(H_CLIP_SAVE);
  for (wchar_t c : std::wstring(L"Both of us")) SendMessageW(hwnd_, WM_CHAR, c, 0);
  const bool offered = save_.full && hand.press_on(H_SAVE_FULL) && !save_.full;  // not this time: with the copy that's here
  hand.press_on(H_SAVE_GO);
  let_run(45'000, [&] { return save_.step != 1; });
  const auto info = probe(clips / L"Both of us.mp4");
  check(save_.step == 2 && info && std::llabs(info->duration_ms - (ed.out() - ed.in())) < 80, std::format("and it's saved as one clip ({} ms, meant {})", info ? info->duration_ms : 0, ed.out() - ed.in()), true);
  hand.press_on(H_SAVE_CLOSE);

  // Once more, with her original first: the clip waits for it, also when you're somewhere else in the app.
  start_multicam();
  start_clip_mode();
  auto& again = clip_.edit;
  again.drag_out(4500);
  again.drag_in(500);
  again.cut(2000, friends);
  again.mix(1).muted[(size_t)ClipSound::Discord] = true;
  again.cut(3000, "");
  hand.press_on(H_CLIP_SAVE);
  for (wchar_t c : std::wstring(L"In full")) SendMessageW(hwnd_, WM_CHAR, c, 0);
  hand.press_on(H_SAVE_FULL);
  hand.press_on(H_SAVE_GO);
  const Entry* e = match();
  const bool waits = save_.step == 3 && e && waiting_in(e->s).size() == 1 && !making_waiting_ && !fs::exists(clips / L"In full.mp4");
  const std::wstring says = e && !waiting_in(e->s).empty() ? wait_text(waiting_in(e->s)[0]) : L"";
  hand.press_on(H_SAVE_CLOSE);
  go(Page::Home);
  original_comes();
  let_run(45'000, [&] { return !making_waiting_; });
  open_match(id);
  e = match();
  const auto full = probe(clips / L"In full.mp4");
  check(offered && waits && full && std::llabs(full->duration_ms - 4000) < 80 && e && waiting_in(e->s).empty() && e->s.extra["clips"].size() == 2,
        std::format("a clip waits for a friend's original, and is made when it's here ({}, {} ms)", narrow(says), full ? full->duration_ms : 0), true);
  go(Page::Home);
}

}  // namespace gl::ui
