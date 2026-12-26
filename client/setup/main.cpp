// Lobby-Tapes-Setup.exe: the small program people download first. It shows the splash, gets the newest
// Lobby Tapes from GitHub, installs it and opens it. No questions: they come in the app's first setup.
//
// Updates use it too. The app downloads a release while nobody waits for it, then starts the setup that
// came with it:  Lobby-Tapes-Setup.exe --install <build> [--wait <process>] [--tray]
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <mutex>
#include <thread>
#include "gl/log.h"
#include "gl/version.h"
#include "guard.h"
#include "ui/gfx.h"
#include "ui/splash.h"
#include "update_fetch.h"

using namespace gl;

namespace {

constexpr UINT WM_LEAVE = WM_APP + 1;
constexpr float kInstallFrom = 0.9f;  // the line's last tenth is the installing

class Setup {
 public:
  int install_build = 0;  // an update the app downloaded; 0 = get everything
  DWORD wait_for = 0;
  bool tray = false;      // an update while nobody looks: no splash, and the app stays in the tray

  int run(HINSTANCE inst) {
    if (tray) {
      work();
      return code_;
    }
    if (!open(inst)) return 1;
    begin();
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
    if (worker_.joinable()) {
      if (stop_) worker_.detach();  // closed while it waits for an answer: it ends with the program
      else worker_.join();
    }
    return code_;
  }

 private:
  bool open(HINSTANCE inst) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"LobbyTapesSetup";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    scale_ = ui::splash_scale();
    w_ = (int)(ui::kSplashW * scale_);
    h_ = (int)(ui::kSplashH * scale_);
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, L"LobbyTapesSetup", L"Lobby Tapes", WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX,
                            wa.left + (wa.right - wa.left - w_) / 2, wa.top + (wa.bottom - wa.top - h_) / 2, w_, h_, nullptr, nullptr, inst, this);
    if (!hwnd_) return false;
    born_ = GetTickCount64();
    paint();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetTimer(hwnd_, 1, 16, nullptr);
    return true;
  }

  void begin() {
    if (worker_.joinable()) worker_.join();
    {
      std::lock_guard l(m_);
      trouble_.clear();
      target_ = 0;
    }
    shown_ = 0;
    worker_ = std::thread([this] { guarded("setup", [&] { work(); }); });
  }

  void say(const std::wstring& line, float target, bool can_close) {
    std::lock_guard l(m_);
    line_ = line;
    target_ = target;
    can_close_ = can_close;
  }

  void fail(const std::wstring& title, const std::string& why) {
    log_warn("setup: {}: {}", narrow(title), why);
    code_ = 1;
    std::lock_guard l(m_);
    line_ = title;
    trouble_ = widen(why);
    can_close_ = true;
  }

  // The newest version can't be had. That's no reason to keep anyone from the one that's already here: the app needs no internet.
  void without(const std::string& why) {
    const bool offline = why == update::kUnreachable;
    if (const auto have = update::installed_app(); !have.empty()) {
      log_warn("setup: {} Opening build {}, which is here already", why, update::build_of(have));
      say(offline ? L"No internet \u00b7 opening the version you have" : L"No update right now \u00b7 opening the version you have", 1, true);
      for (int i = 0; i < 20 && !stop_; ++i) Sleep(100);  // time to read it
      if (!stop_) open_app(have, 0);
      return;
    }
    if (!offline) return fail(L"Couldn't get Lobby Tapes", why);
    log_warn("setup: {}", why);
    fail(L"No internet", "It's needed once, to download Lobby Tapes. After that, recording works without it.");
  }

  // Everything it does, on its own thread so the splash keeps moving.
  void work() {
    code_ = 0;
    std::optional<UpdateInfo> u;
    std::string why;
    if (install_build) {
      say(std::format(L"Updating to build {}", install_build), kInstallFrom, false);
      if (wait_for)
        if (HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, wait_for)) {
          WaitForSingleObject(p, 30'000);
          CloseHandle(p);
        }
      u = update::waiting(install_build - 1);
      if (!u || u->build != install_build) {
        log_warn("setup: build {} isn't here", install_build);
        code_ = 1;
        return open_app(update::installed_app(), 0);
      }
    } else {
      say(L"Looking for the newest version\u2026", 0.02f, true);
      u = update::newest(&why);
      if (stop_) return;
      if (!u) return without(why);
      if (const auto have = update::installed_app(); update::build_of(have) > u->build) {
        log_info("setup: build {} is installed, newer than {}", update::build_of(have), u->build);
        return open_app(have, 0);
      }
      const auto got = update::fetch(*u, [&](uint64_t done, uint64_t total) {
        say(L"Getting Lobby Tapes \u00b7 " + widen(download_text(done, total)), 0.03f + (kInstallFrom - 0.03f) * (float)((double)done / total), true);
        return !stop_;
      }, &why);
      if (got == update::Got::Stopped) return;
      if (got == update::Got::Failed) return without(why);
      say(L"Setting it up\u2026", kInstallFrom, false);
    }
    if (!install(*u, &why)) {
      if (!install_build) return fail(L"Couldn't install Lobby Tapes", why);
      log_error("setup: {}", why);
      code_ = 1;
      return open_app(update::installed_app(), 0);  // the version that was there; it tells what happened
    }
    update::place_media(*u);
    log_info("setup: build {} is installed", u->build);
    say(install_build ? std::format(L"Updating to build {}", install_build) : std::wstring(L"Opening\u2026"), 1, false);
    open_app(update::installed_app(), u->build);
  }

  bool install(const UpdateInfo& u, std::string* why) {
    const auto* f = u.find(UpdateFile::App);
    const auto exe = update::file_of(u, *f);
    if (!update::matches(exe, *f)) {
      *why = "The download isn't complete.";
      return false;
    }
    std::wstring cmd = L"\"" + exe.wstring() + L"\" /S";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &si, &pi)) {
      *why = std::format("Windows didn't let the installer start (error {}).", GetLastError());
      return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD rc = 1;
    GetExitCodeProcess(pi.hProcess, &rc);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    const int now = update::build_of(update::installed_app());
    if (rc == 0 && now == u.build) return true;
    log_warn("setup: the installer ended with {}, build {} is installed", rc, now);
    *why = "Lobby Tapes may still be open and saving a recording. Close it, then try again.";
    return false;
  }

  void open_app(const fs::path& exe, int updated_to) {
    if (exe.empty()) return leave();
    SetEnvironmentVariableW(L"LOBBYTAPES_TEST_BUILD", nullptr);  // the test's older app has been replaced
    std::wstring cmd = L"\"" + exe.wstring() + L"\"" + (tray ? L" --tray" : L" --after-setup");
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &si, &pi)) {
      log_error("setup: {} didn't start ({})", narrow(exe.wstring()), GetLastError());
      return leave();
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    // The splash stays until there's a window to look at.
    for (int i = 0; i < 80 && hwnd_ && !stop_; ++i) {
      struct Look { DWORD pid; bool found; } look{pi.dwProcessId, false};
      EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* l = reinterpret_cast<Look*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        RECT r{};
        if (pid == l->pid && IsWindowVisible(h) && GetWindowRect(h, &r) && r.right - r.left > 500) l->found = true;
        return !l->found;
      }, reinterpret_cast<LPARAM>(&look));
      if (look.found || WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) break;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    leave();
  }

  void leave() { if (hwnd_) PostMessageW(hwnd_, WM_LEAVE, 0, 0); }

  void paint() {
    const uint64_t now = GetTickCount64();
    ui::SplashView v;
    v.t = (now - born_) / 1000.f;
    v.working = true;
    v.hover = hover_;
    float target;
    {
      std::lock_guard l(m_);
      v.line = line_;
      v.trouble = trouble_;
      v.can_close = can_close_;
      target = target_;
    }
    // Glides to where it is, and creeps on while the installer works (it says nothing in between).
    if (target >= kInstallFrom && target < 1) target += (0.99f - target) * 0.7f;
    const float speed = target >= 1 ? 0.2f : target > kInstallFrom ? 0.012f : 0.06f;
    if (target > shown_) shown_ += (target - shown_) * speed;
    v.progress = shown_;
    float alpha = std::min(1.f, v.t / 0.25f);
    if (leaving_) alpha = std::min(alpha, 1 - (now - leaving_) / 350.f);
    if (alpha <= 0 && leaving_) {
      DestroyWindow(hwnd_);
      return;
    }
    HBITMAP bmp = ui::render_dib(w_, h_, [&](ID2D1RenderTarget* rt) { ui::draw_splash(rt, v, scale_); });
    RECT r{};
    GetWindowRect(hwnd_, &r);
    ui::present_layered(hwnd_, bmp, r.left, r.top, w_, h_, (BYTE)(std::max(0.f, alpha) * 255));
    DeleteObject(bmp);
  }

  int button_at(int x, int y) {
    ui::SplashView v;
    std::lock_guard l(m_);
    v.trouble = trouble_;
    v.can_close = can_close_;
    return ui::splash_button_at(v, x / scale_, y / scale_);
  }

  LRESULT handle(UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
      case WM_TIMER: paint(); return 0;
      case WM_LEAVE:
        if (!leaving_) leaving_ = GetTickCount64();
        return 0;
      case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd_, &p);
        hover_ = button_at(p.x, p.y);
        return hover_ ? HTCLIENT : HTCAPTION;  // drag it anywhere else
      }
      case WM_MOUSELEAVE:
      case WM_NCMOUSELEAVE: hover_ = 0; return 0;
      case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        return 0;
      }
      case WM_NCLBUTTONDBLCLK: return 0;
      case WM_LBUTTONUP: {
        const int b = button_at(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (b == ui::SPLASH_AGAIN) begin();
        if (b == ui::SPLASH_CLOSE) close();
        return 0;
      }
      case WM_KEYDOWN:
        if (wp == VK_ESCAPE) close();
        return 0;
      case WM_CLOSE: close(); return 0;
      case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd_, m, wp, lp);
  }

  // What was downloaded stays: opening the setup again carries on from there.
  void close() {
    {
      std::lock_guard l(m_);
      if (!can_close_) return;  // in the middle of installing
    }
    stop_ = true;
    leave();
  }

  static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
      auto* self = static_cast<Setup*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
      self->hwnd_ = h;
      SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Setup*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return self ? self->handle(m, wp, lp) : DefWindowProcW(h, m, wp, lp);
  }

  HWND hwnd_ = nullptr;
  float scale_ = 1, shown_ = 0;
  int w_ = 0, h_ = 0, hover_ = 0;
  uint64_t born_ = 0, leaving_ = 0;
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<int> code_{0};
  std::mutex m_;
  std::wstring line_, trouble_;
  float target_ = 0;
  bool can_close_ = false;
};

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  Setup s;
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  for (int i = 1; i < argc; ++i) {
    const std::wstring a = argv[i];
    if (a == L"--install" && i + 1 < argc) s.install_build = _wtoi(argv[++i]);
    else if (a == L"--wait" && i + 1 < argc) s.wait_for = (DWORD)_wtoi(argv[++i]);
    else if (a == L"--tray") s.tray = true;
  }
  if (!s.install_build) s.tray = false;
  // Opened twice: the first one is already busy.
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\LobbyTapesSetup");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (HWND w = FindWindowW(L"LobbyTapesSetup", nullptr)) SetForegroundWindow(w);
    return 0;
  }
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  Log::init(update::folder(), "setup", 1 << 20, 1);
  log_info("Lobby Tapes setup {}{}", version_full(), s.install_build ? std::format(", installing build {}", s.install_build) : std::string());
  const int rc = s.run(inst);
  log_info("setup ends ({})", rc);
  Log::shutdown();
  if (mutex) CloseHandle(mutex);
  ExitProcess((UINT)rc);
}
