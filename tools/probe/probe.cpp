// For a while: finds out how Windows' own player seeks and draws while it's paused. Taken out again when that's fixed.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfplay.h>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

static ULONGLONG t0;
static int ms() { return (int)(GetTickCount64() - t0); }
static const char* st_name(int s) { static const char* n[] = {"empty", "stopped", "playing", "paused", "shutdown"}; return s >= 0 && s < 5 ? n[s] : "?"; }
static bool verbose = true;

struct Events final : IMFPMediaPlayerCallback {
  ULONG refs = 1;
  int arrived = 0, stepped = 0, ready = 0;
  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    if (id != __uuidof(IUnknown) && id != __uuidof(IMFPMediaPlayerCallback)) { *out = nullptr; return E_NOINTERFACE; }
    *out = static_cast<IMFPMediaPlayerCallback*>(this); AddRef(); return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
  STDMETHODIMP_(ULONG) Release() override { const ULONG n = --refs; if (!n) delete this; return n; }
  STDMETHODIMP_(void) OnMediaPlayerEvent(MFP_EVENT_HEADER* e) override {
    static const char* n[] = {"PLAY", "PAUSE", "STOP", "POSITION_SET", "RATE_SET", "ITEM_CREATED", "ITEM_SET", "FRAME_STEP", "ITEM_CLEARED", "MF", "ERROR", "ENDED", "AUTH"};
    const int k = (int)e->eEventType;
    if (e->eEventType == MFP_EVENT_TYPE_POSITION_SET) ++arrived;
    if (e->eEventType == MFP_EVENT_TYPE_FRAME_STEP) ++stepped;
    if (e->eEventType == MFP_EVENT_TYPE_MEDIAITEM_SET) ++ready;
    if (verbose) printf("  %5d  event %s hr %08x state %s\n", ms(), k >= 0 && k < 13 ? n[k] : "?", (unsigned)e->hrEvent, st_name(e->eState));
  }
};

static HWND top, vid;
static IMFPMediaPlayer* p;
static Events* ev;

static void pump(int for_ms) {
  const ULONGLONG until = GetTickCount64() + for_ms;
  do {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    Sleep(4);
  } while (GetTickCount64() < until);
}
static int state() { MFP_MEDIAPLAYER_STATE s = MFP_MEDIAPLAYER_STATE_EMPTY; p->GetState(&s); return (int)s; }
static int pos() {
  PROPVARIANT v; PropVariantInit(&v);
  if (FAILED(p->GetPosition(MFP_POSITIONTYPE_100NS, &v))) return -1;
  const int r = (int)((v.vt == VT_I8 ? v.hVal.QuadPart : (LONGLONG)v.uhVal.QuadPart) / 10000); PropVariantClear(&v); return r;
}
static int picture() {  // which picture is on the screen: they get lighter one by one
  POINT o{160, 90}; ClientToScreen(vid, &o);
  HDC dc = GetDC(nullptr); const COLORREF c = GetPixel(dc, o.x, o.y); ReleaseDC(nullptr, dc);
  return (int)(GetGValue(c) * 219.0 / 255 + 0.5);
}
static HRESULT go(int to) { PROPVARIANT v; PropVariantInit(&v); v.vt = VT_I8; v.hVal.QuadPart = to * 10000LL; return p->SetPosition(MFP_POSITIONTYPE_100NS, &v); }

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); if (h == vid && p) p->UpdateVideo(); EndPaint(h, &ps); return 0; }
  if (m == WM_ERASEBKGND) return 1;
  return DefWindowProcW(h, m, w, l);
}

static bool open(const wchar_t* f, bool wait) {
  vid = CreateWindowExW(0, L"probe", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 320, 180, top, nullptr, GetModuleHandleW(nullptr), nullptr);
  ev = new Events;
  HRESULT hr = MFPCreateMediaPlayer(nullptr, FALSE, 0, ev, vid, &p);
  IMFPMediaItem* item = nullptr;
  if (SUCCEEDED(hr)) hr = p->CreateMediaItemFromURL(f, TRUE, 0, &item);
  if (SUCCEEDED(hr)) hr = p->SetMediaItem(item);
  if (item) item->Release();
  if (FAILED(hr)) { printf("open failed %08x\n", (unsigned)hr); return false; }
  if (wait) for (int i = 0; i < 500 && !ev->ready; ++i) pump(10);
  return true;
}
static void shut() { if (p) { p->Shutdown(); p->Release(); p = nullptr; } if (ev) ev->Release(); ev = nullptr; DestroyWindow(vid); vid = nullptr; }

// Look every 10 ms for so long; say what changes.
static void watch(int for_ms, int step_when_arrived = -1, int how = 0) {
  int ls = -9, lp = -9, lpic = -9;
  const int until = ms() + for_ms;
  while (ms() < until) {
    if (step_when_arrived >= 0 && ev->arrived >= step_when_arrived) {
      HRESULT hr = how == 0 ? p->FrameStep() : how == 1 ? p->UpdateVideo() : S_OK;
      printf("  %5d  %s -> %08x\n", ms(), how == 0 ? "FrameStep" : "UpdateVideo", (unsigned)hr);
      step_when_arrived = -1;
    }
    const int s = state(), q = pos(), pic = picture();
    if (s != ls || pic != lpic || std::abs(q - lp) > 300) printf("  %5d  %s at %d ms, picture %d\n", ms(), st_name(s), q, pic);
    if (s != ls || pic != lpic || std::abs(q - lp) > 300) { ls = s; lp = q; lpic = pic; }
    pump(10);
  }
}
static void title(const char* t) { printf("\n== %s\n", t); t0 = GetTickCount64(); }

int wmain(int, wchar_t** a) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  SetProcessDPIAware();
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  MFStartup(MF_VERSION, MFSTARTUP_FULL);
  WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"probe"; RegisterClassW(&wc);
  top = CreateWindowExW(WS_EX_TOPMOST, L"probe", L"probe", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 40, 40, 400, 260, nullptr, nullptr, wc.hInstance, nullptr);
  SetForegroundWindow(top);
  const wchar_t* f = a[1];

  title("opened, never played: go to 2000 (picture 60), step when it's there");
  if (!open(f, true)) return 1;
  printf("  %5d  SetPosition %08x state %s\n", ms(), (unsigned)go(2000), st_name(state()));
  watch(1500, 1, 0);
  printf("  then play\n"); p->Play(); watch(1200); shut();

  title("opened, never played: SetPosition straight away, not waiting for the file");
  if (!open(f, false)) return 1;
  { HRESULT hr; int n = 0; while (FAILED(hr = go(2000)) && n++ < 300) pump(16); printf("  %5d  taken after %d tries %08x state %s\n", ms(), n, (unsigned)hr, st_name(state())); }
  watch(1500, 1, 0); shut();

  title("opened, Pause first, go to 2000, step when it's there");
  if (!open(f, true)) return 1;
  printf("  %5d  Pause %08x\n", ms(), (unsigned)p->Pause()); pump(300);
  printf("  %5d  SetPosition %08x state %s\n", ms(), (unsigned)go(2000), st_name(state()));
  watch(1500, ev->arrived + 1, 0); shut();

  for (int how = 0; how < 3; ++how) {
    title(how == 0 ? "played, paused, go to 3000 (picture 90): FrameStep when it's there" : how == 1 ? "same: UpdateVideo when it's there" : "same: nothing");
    if (!open(f, true)) return 1;
    p->Play(); watch(900); p->Pause(); pump(300);
    printf("  %5d  SetPosition %08x state %s\n", ms(), (unsigned)go(3000), st_name(state()));
    watch(1200, ev->arrived + 1, how);
    printf("  %5d  again, back to 1000 (picture 30): SetPosition %08x\n", ms(), (unsigned)go(1000));
    watch(1200, ev->arrived + 1, how);
    printf("  then play from 2000\n"); go(2000); p->Play(); watch(1000);
    shut();
  }

  title("played, paused, dragged: 12 places, 80 ms apart, FrameStep when it's there (300 ms at most)");
  if (!open(f, true)) return 1;
  p->Play(); pump(700); p->Pause(); pump(200);
  { verbose = false; int asked = ev->arrived, last = 0; bool want = false; ULONGLONG at = 0;
    for (int i = 0; i < 90; ++i) {
      if (i % 5 == 0 && i < 60) { last = 500 + i / 5 * 250; if (SUCCEEDED(go(last))) ++asked; want = true; at = GetTickCount64(); }
      if (want && (ev->arrived >= asked || GetTickCount64() - at > 300) && (state() == 3 || state() == 1)) { p->FrameStep(); want = false; }
      pump(16);
      if (i % 5 == 4) printf("  %5d  asked for %d (picture %d): %s at %d, picture %d; asked %d, arrived %d, stepped %d\n", ms(), last, last * 30 / 1000, st_name(state()), pos(), picture(), asked, ev->arrived, ev->stepped);
    } verbose = true; }
  printf("  then play from 997\n"); printf("  %5d  %08x", ms(), (unsigned)go(997)); printf(" %08x\n", (unsigned)p->Play()); watch(2500); shut();

  title("at 4000 after a step, straight to 997 and play");
  if (!open(f, true)) return 1;
  p->Play(); pump(500); p->Pause(); pump(200); go(4000); pump(100); p->FrameStep(); pump(20);
  printf("  %5d  %08x", ms(), (unsigned)go(997)); printf(" %08x\n", (unsigned)p->Play()); watch(2500); shut();

  title("stopped after opening, straight to 997 and play");
  if (!open(f, true)) return 1;
  printf("  %5d  %08x", ms(), (unsigned)go(997)); printf(" %08x\n", (unsigned)p->Play()); watch(1500); shut();
  printf("\ndone\n");
  return 0;
}
