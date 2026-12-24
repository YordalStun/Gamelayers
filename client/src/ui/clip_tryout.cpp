// The self-test of the clip editor: everything a player does with it, in the real window, with real clicks and keys.
#include "ui/library.h"
#include "ui/library_parts.h"
#include <cmath>
#include <format>
#include "gl/log.h"
#include "gl/util.h"
#include "../muxer.h"

namespace gl::ui {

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

  auto draw = [&] { InvalidateRect(hwnd_, nullptr, FALSE); UpdateWindow(hwnd_); };
  auto send = [&](UINT m, float x, float y, HWND to = nullptr) {
    SendMessageW(to ? to : hwnd_, m, m == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM((short)std::lround(x * scale), (short)std::lround(y * scale)));
  };
  auto box = [&](int hit, int arg = 0) {
    draw();
    for (auto& h : cv_.hits()) if (h.id == hit && h.arg == arg) return h.r;
    return D2D1_RECT_F{};
  };
  auto press_on = [&](int hit, int arg = 0) {
    const auto r = box(hit, arg);
    if (r.right <= r.left) return false;
    send(WM_LBUTTONDOWN, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    send(WM_LBUTTONUP, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    return true;
  };
  auto key = [&](WPARAM k) { SendMessageW(hwnd_, WM_KEYDOWN, k, 0); };
  auto drag = [&](D2D1_RECT_F r, float from, float to, int wait = 0) {  // along it, 0..1, in small steps like a hand
    const float y = (r.top + r.bottom) / 2, w = r.right - r.left;
    send(WM_LBUTTONDOWN, r.left + w * from, y);
    for (int i = 1; i <= 12; ++i) {
      send(WM_MOUSEMOVE, r.left + w * (from + (to - from) * (float)i / 12), y);
      if (wait) let_run(wait);
    }
  };
  auto drop = [&](D2D1_RECT_F r, float at) { send(WM_LBUTTONUP, r.left + (r.right - r.left) * at, (r.top + r.bottom) / 2); };

  // The timeline can be dragged, on the ordinary page too: the picture follows while you do.
  const auto line = box(H_TIMELINE);
  drag(line, 0.1f, 0.4f, 60);
  const int64_t held = pos_ms();
  const bool video = player_.is_open();
  int shown = -1;
  const int want = (int)(dur * 0.4 * 60 / 1000);
  if (video) let_run(2500, [&] { return std::abs((shown = picture_on_screen(hwnd_, video_, scale)) - want) <= 4; });
  drop(line, 0.4f);
  let_run(200);
  check(std::llabs(held - (int64_t)(dur * 0.4)) < 60, std::format("dragging the timeline moves the playhead ({} ms, meant {})", held, (int64_t)(dur * 0.4)), true);
  if (!video) check(false, "clip editor: this PC can't play the test video, so playing isn't tested", false);
  else {
    check(std::abs(shown - want) <= 4, std::format("and the picture follows while it's held (picture {}, meant {})", shown, want), false);
    check(player_.playing(), "and it plays on when it's let go", true);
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
  send(WM_LBUTTONDOWN, gx, gy);
  for (int i = 1; i <= 8; ++i) send(WM_MOUSEMOVE, clip_.strip.left + (float)(in0 + 60 * i - clip_.from) * per, gy);
  send(WM_LBUTTONUP, clip_.strip.left + (float)(in0 + 480 - clip_.from) * per, gy);
  const int64_t in1 = ed.in();
  press_on(H_UNDO);
  check(std::llabs(in1 - in0 - 480) < 30 && ed.in() == in0, std::format("the start can be dragged, and Undo puts it back ({} ms, {} ms, {} ms)", in0, in1, ed.in()), true);
  if (video) { player_.pause(); let_run(100); }

  // The mixer.
  const auto fader = box(H_FADER, (int)ClipSound::Discord);
  const float fx = (fader.left + fader.right) / 2;
  send(WM_LBUTTONDOWN, fx, clip_.upright ? fader.top + 12 : (fader.top + fader.bottom) / 2);
  send(WM_MOUSEMOVE, clip_.upright ? fx : fader.left + 1, clip_.upright ? fader.bottom - 1 : (fader.top + fader.bottom) / 2);
  send(WM_LBUTTONUP, clip_.upright ? fx : fader.left + 1, clip_.upright ? fader.bottom - 1 : (fader.top + fader.bottom) / 2);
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
      const auto lv = clip_.sound.levels();
      for (auto& t : sound_tracks()) if ((size_t)t.track < lv.size()) {
        if (t.kind == ClipSound::Game) game = std::max(game, lv[(size_t)t.track]);
        if (t.kind == ClipSound::Discord) disc = std::max(disc, lv[(size_t)t.track]);
      }
      return false;
    });
    let_run((int)(ed.out() - ed.in()) + 3000, [&] { return !clip_.preview; });
    const int64_t end = pos_ms();
    check(on && !player_.playing() && std::llabs(end - ed.out()) < 250, std::format("the preview plays the clip and stops at its end ({} ms, meant {})", end, ed.out()), true);
    check(game > 0.1f && disc < 0.01f, std::format("and it sounds like the mixer says (game {:.2f}, Discord {:.2f})", game, disc), false);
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
  let_run(400);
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

}  // namespace gl::ui
