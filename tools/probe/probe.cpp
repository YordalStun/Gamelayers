// For a while: tries the app's own player on real Windows, the way the clip editor uses it.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include "ui/player.h"
#include "gl/log.h"
#include "muxer.h"
namespace gl {
std::vector<std::vector<float>> audio_envelopes(const std::filesystem::path&, int64_t, int, int64_t) { return {}; }
}
using gl::ui::VideoPlayer;
static ULONGLONG t0;
static int ms() { return (int)(GetTickCount64() - t0); }
static HWND top;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
  return m == WM_ERASEBKGND ? 1 : DefWindowProcW(h, m, w, l);
}
static int picture() {
  POINT o{160, 90}; ClientToScreen(top, &o);
  HDC dc = GetDC(nullptr); const COLORREF c = GetPixel(dc, o.x, o.y); ReleaseDC(nullptr, dc);
  return (int)(GetGValue(c) * 219.0 / 255 + 0.5);
}
static VideoPlayer pl;
static std::string last;
// Like the app: a tick every 33 ms, `heavy` ms of drawing in each.
static int run(int for_ms, int heavy, const std::function<bool()>& done = nullptr) {
  const ULONGLONG end = GetTickCount64() + for_ms;
  ULONGLONG next = 0;
  while (GetTickCount64() < end) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (GetTickCount64() >= next) {
      next = GetTickCount64() + 33;
      pl.tick();
      Sleep(heavy);
      char b[200];
      snprintf(b, sizeof b, "playing %d wants %d seeking %d showing %d", pl.playing(), pl.wants_play(), pl.seeking(), pl.showing());
      if (last != b) printf("  %5d  %s at %d, picture %d\n", ms(), b, (int)pl.position_ms(), picture()), last = b;
    }
    Sleep(4);
    if (done && done()) return 1;
  }
  return 0;
}
static int bad = 0;
static void check(bool ok, const char* what, int a, int b) { printf("%s %s (%d, meant %d)\n", ok ? "PASS" : "FAIL", what, a, b); bad += !ok; }
static bool near_(int a, int b, int d) { return std::abs(a - b) <= d; }

int wmain(int, wchar_t** a) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  SetProcessDPIAware();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"probe"; RegisterClassW(&wc);
  top = CreateWindowExW(WS_EX_TOPMOST, L"probe", L"probe", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 40, 40, 400, 260, nullptr, nullptr, wc.hInstance, nullptr);
  for (int heavy : {0, 60}) {
    printf("\n== drawing takes %d ms\n", heavy);
    t0 = GetTickCount64(); last.clear();
    // Dragged along the timeline before the file is even open.
    if (!pl.open(top, a[1])) { printf("FAIL open\n"); return 1; }
    pl.place({0, 0, 320, 180});
    for (int i = 1; i <= 10; ++i) { pl.show(200 * i); run(80, heavy); }
    int waited = ms();
    run(6000, heavy, [] { return near_(picture(), 60, 2); });
    printf("  the picture took %d ms\n", ms() - waited);
    check(near_(picture(), 60, 2), "the picture follows while it's held", picture(), 60);
    // Let go: it plays from there.
    pl.seek(2000); pl.play();
    run(4000, heavy, [] { return pl.playing() && !pl.seeking() && pl.position_ms() > 2100; });
    check(pl.playing(), "it plays on", (int)pl.position_ms(), 2100);
    pl.pause();
    check(!pl.playing(), "paused at once", pl.playing(), 0);
    pl.show(2000); run(300, heavy);
    check(near_(picture(), 60, 1) && near_((int)pl.position_ms(), 2000, 5), "back there, still", picture(), 60);
    for (int at : {1000, 4000, 997, 4002, 500}) { pl.show(at); run(300, heavy); check(near_(picture(), at * 30 / 1000, 1) && near_((int)pl.position_ms(), at, 5), "goes there and shows it", picture(), at * 30 / 1000); }
    // Many at once: only the last counts.
    for (int i = 0; i < 6; ++i) pl.show(3000 - 300 * i);
    t0 = GetTickCount64(); run(1500, heavy, [] { return !pl.showing() && near_(picture(), 45, 1); });
    check(near_(picture(), 45, 1), "six at once", picture(), 45); printf("  took %d ms\n", ms());
    // The preview: from the start of the clip to its end.
    pl.show(4002); run(200, heavy);
    t0 = GetTickCount64();
    pl.seek(997); pl.play();
    run(5000, heavy, [] { return pl.playing() && !pl.seeking(); });
    check(pl.playing() && pl.position_ms() < 2000, "the preview starts at the start", (int)pl.position_ms(), 997);
    run(6000, heavy, [] { return !pl.wants_play() || pl.position_ms() >= 4002; });
    pl.pause();
    check(!pl.playing() && near_((int)pl.position_ms(), 4002, 250), "and stops at the end", (int)pl.position_ms(), 4002);
    // After a jump the playhead only goes on, and it's never on its way again.
    for (int from : {500, 2500}) {
      pl.seek(from); pl.play();
      int prev = -1, back = 0, quiet = 0; bool there = false;
      run(1800, heavy, [&] {
        const int p = (int)pl.position_ms();
        if (p < prev - 40) ++back;
        if (there && pl.seeking()) ++quiet;
        there |= pl.playing() && !pl.seeking();
        prev = p;
        return false;
      });
      check(there && back == 0 && quiet == 0 && prev > from + 900, "after a jump it only goes on", prev, from + 1500);
    }
    // To the very end of the file.
    pl.seek(4500); pl.play();
    run(3000, heavy, [] { return !pl.wants_play(); });
    check(!pl.wants_play(), "stops by itself at the end of the file", pl.wants_play(), 0);
    pl.show(1000); run(500, heavy);
    check(near_(picture(), 30, 1), "and can go back after that", picture(), 30);
    pl.play(); run(500, heavy); check(pl.playing() && pl.position_ms() > 1100, "and play", (int)pl.position_ms(), 1400);
    pl.close();
  }
  printf("\n%d wrong\n", bad);
  return bad != 0;
}
