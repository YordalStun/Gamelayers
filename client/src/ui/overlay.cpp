#include "ui/overlay.h"
#include <mmsystem.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include "ui/gfx.h"
#include "ui/mark.h"

namespace gl::ui {
namespace {

float ease_out(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }

// A soft two-note chime, built once as an in-memory WAV.
std::vector<char> make_chime(bool high) {
  const int rate = 44100;
  const float notes[2][2] = {{880.f, 1318.5f}, {987.8f, 1480.f}};
  const float* f = notes[high ? 1 : 0];
  const int n1 = rate * 11 / 100, n2 = rate * 26 / 100, total = n1 + n2;
  std::vector<int16_t> pcm(total);
  for (int i = 0; i < total; ++i) {
    const bool second = i >= n1;
    const int j = second ? i - n1 : i;
    const int len = second ? n2 : n1;
    const float tt = (float)j / rate;
    const float env = std::min(1.f, j / (rate * 0.005f)) * std::exp(-4.5f * j / (float)len);
    const float fr = second ? f[1] : f[0];
    const float v = std::sin(6.2831853f * fr * tt) * 0.6f + std::sin(6.2831853f * fr * 2 * tt) * 0.15f;
    pcm[i] = (int16_t)(v * env * 0.35f * 32767);
  }
  std::vector<char> wav(44 + pcm.size() * 2);
  auto put32 = [&](int off, uint32_t v) { std::memcpy(&wav[off], &v, 4); };
  auto put16 = [&](int off, uint16_t v) { std::memcpy(&wav[off], &v, 2); };
  std::memcpy(&wav[0], "RIFF", 4);
  put32(4, (uint32_t)wav.size() - 8);
  std::memcpy(&wav[8], "WAVEfmt ", 8);
  put32(16, 16);
  put16(20, 1);
  put16(22, 1);
  put32(24, rate);
  put32(28, rate * 2);
  put16(32, 2);
  put16(34, 16);
  std::memcpy(&wav[36], "data", 4);
  put32(40, (uint32_t)pcm.size() * 2);
  std::memcpy(&wav[44], pcm.data(), pcm.size() * 2);
  return wav;
}

}  // namespace

// ---- Badge ------------------------------------------------------------------
constexpr int kBadgeH = 56;
constexpr DWORD kFadeIn = 160, kHold = 2600, kFadeOut = 450;

void Badge::init(HINSTANCE inst) {
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesBadge";
  RegisterClassW(&wc);
  hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                          L"LobbyTapesBadge", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
  SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

void Badge::play_chime(bool highlight) {
  static const std::vector<char> normal = make_chime(false), high = make_chime(true);
  const auto& w = highlight ? high : normal;
  PlaySoundW(reinterpret_cast<LPCWSTR>(w.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void Badge::show(HWND game, const std::wstring& title, const std::wstring& detail, bool sound, bool highlight) {
  if (sound) play_chime(highlight);
  if (!hwnd_) return;
  title_ = title;
  detail_ = detail;
  highlight_ = highlight;
  HMONITOR mon = MonitorFromWindow(game ? game : GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(mon, &mi);
  w_ = 300;
  h_ = kBadgeH;
  x_ = mi.rcMonitor.left + (mi.rcMonitor.right - mi.rcMonitor.left - w_) / 2;
  y_ = mi.rcMonitor.top + 28;
  shown_at_ = GetTickCount();
  redraw();
  SetWindowPos(hwnd_, HWND_TOPMOST, x_, y_, w_, h_, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  SetTimer(hwnd_, 1, 16, nullptr);
}

void Badge::redraw() {
  const DWORD t = GetTickCount() - shown_at_;
  float a = 1.f;
  if (t < kFadeIn) a = t / (float)kFadeIn;
  else if (t > kFadeIn + kHold) a = 1.f - std::min(1.f, (t - kFadeIn - kHold) / (float)kFadeOut);
  const float slide = (1 - ease_out(t / (float)kFadeIn)) * -8;
  HBITMAP bmp = render_dib(w_, h_, [&](ID2D1RenderTarget* rt) {
    rt->SetTransform(D2D1::Matrix3x2F::Translation(0, slide));
    ComPtr<ID2D1SolidColorBrush> bg, edge;
    rt->CreateSolidColorBrush(rgb(kNight, 0.92f), &bg);
    rt->CreateSolidColorBrush(rgb(highlight_ ? kTapeYellow : kTapeRed, 0.9f), &edge);
    D2D1_ROUNDED_RECT rr{{1, 1, (float)w_ - 1, (float)h_ - 1}, (h_ - 2) / 2.f, (h_ - 2) / 2.f};
    rt->FillRoundedRectangle(rr, bg.Get());
    rt->DrawRoundedRectangle(rr, edge.Get(), 1.5f);
    draw_mark(rt, {10, 8, 50, 48});
    draw_text(rt, title_, {58, 8, (float)w_ - 16, 30}, 15, kText, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    draw_text(rt, detail_, {58, 28, (float)w_ - 16, 48}, 12, kMuted);
  });
  present_layered(hwnd_, bmp, x_, y_, w_, h_, (BYTE)(std::clamp(a, 0.f, 1.f) * 255));
  DeleteObject(bmp);
  if (t > kFadeIn + kHold + kFadeOut) {
    KillTimer(hwnd_, 1);
    ShowWindow(hwnd_, SW_HIDE);
  }
}

LRESULT CALLBACK Badge::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_TIMER) {
    if (auto* b = reinterpret_cast<Badge*>(GetWindowLongPtrW(h, GWLP_USERDATA))) b->redraw();
    return 0;
  }
  if (m == WM_NCHITTEST) return HTTRANSPARENT;
  return DefWindowProcW(h, m, w, l);
}

}  // namespace gl::ui
