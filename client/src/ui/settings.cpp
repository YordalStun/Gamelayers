#include "ui/settings.h"
#include "ui/ambience.h"
#include "ui/mark.h"
#include <dwmapi.h>
#include <initguid.h>  // define PKEY_Device_FriendlyName here
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <format>
#include "../guard.h"
#include "../hotkeys.h"
#include "../paths.h"
#include "gl/packs.h"
#include "gl/log.h"
#include "gl/util.h"

namespace gl::ui {
using Microsoft::WRL::ComPtr;
namespace {

constexpr float kNav = 220, kPad = 30;
enum HitId { H_NAV = 1, H_TEMPLATE, H_ADVANCED, H_DROP, H_TOGGLE, H_HOTKEY, H_MINUS, H_PLUS, H_BUTTON, H_GAME, H_UNIGNORE, H_VOLUME };
enum Key {
  K_NONE, K_QUALITY, K_FPS, K_ENCODER, K_CODEC, K_BITRATE, K_MIC, K_DISCORD, K_MIC_MONO, K_AAC, K_HK_MARK, K_HK_TOGGLE,
  K_HK_LIB, K_BADGE, K_SOUND, K_PRE, K_POST, K_OTHER_GAMES, K_DIR, K_CAP, K_ARCH_DIR, K_ARCH_CAP, K_RETENTION, K_ARCHIVE_ON,
  K_ARCHIVE_CODEC, K_ARCHIVE_WINDOW, K_START_WIN, K_SERVER_OPEN, K_SELFTEST, K_FIRST_SETUP,
  K_OPEN_LOGS, K_OPEN_DATA, K_RES, K_BENCH_ASK, K_BENCH_YES, K_BENCH_NO, K_BENCH_STOP, K_BENCH_USE, K_UPDATE, K_AUTO_UPDATE, K_THEME, K_MOVING, K_SOUNDS, K_VOLUME
};
const wchar_t* kPages[] = {L"Recording", L"Audio", L"Hotkeys & markers", L"Games", L"Storage", L"Crew Clips", L"About", L"Look"};
constexpr int kPageCount = 8;
constexpr int kOrder[kPageCount] = {0, 1, 2, 3, 4, 5, 7, 6};  // About stays last

std::wstring w(const std::string& s) { return widen(s); }

struct Opt { std::string value; std::wstring label; };

std::vector<Opt> options(int key) {
  switch (key) {
    case K_QUALITY: return {{"light", L"Light \u2014 smallest files"}, {"balanced", L"Balanced"}, {"high", L"High \u2014 best picture"}};
    case K_RES: return {{"720", L"720p"}, {"1080", L"1080p"}, {"1440", L"1440p"}, {"0", L"Match the game"}};
    case K_FPS: return {{"30", L"30 fps"}, {"60", L"60 fps"}, {"120", L"120 fps"}, {"144", L"144 fps"}};
    case K_ENCODER: return {{"auto", L"Automatic (NVIDIA NVENC if you have it)"}, {"nvenc", L"NVIDIA NVENC"}, {"software", L"Windows encoder"}};
    case K_CODEC: return {{"h264", L"H.264 \u2014 plays everywhere"}, {"hevc", L"HEVC \u2014 smaller"}, {"av1", L"AV1 \u2014 smallest (RTX 40+)"}};
    case K_BITRATE: return {{"0", L"Automatic"}, {"10000", L"10 Mb/s"}, {"20000", L"20 Mb/s"}, {"40000", L"40 Mb/s"}, {"60000", L"60 Mb/s"}};
    case K_AAC: return {{"128", L"128 kb/s"}, {"160", L"160 kb/s"}, {"192", L"192 kb/s"}, {"256", L"256 kb/s"}};
    case K_ARCHIVE_CODEC: return {{"av1", L"AV1 (small, plays on most PCs)"}, {"hevc", L"H.265"}, {"h264", L"H.264 (largest)"},
                                   {"vvc", L"H.266 (smallest, very slow, few PCs can play it)"}};
    case K_ARCHIVE_WINDOW:
      return {{"01:00-07:00", L"01:00 \u2013 07:00"}, {"00:00-06:00", L"00:00 \u2013 06:00"}, {"02:00-08:00", L"02:00 \u2013 08:00"},
              {"00:00-24:00", L"Any time the PC is idle"}};
  }
  return {};
}

std::string current(const Config& c, int key) {
  switch (key) {
    case K_QUALITY: return c.quality;
    case K_RES: return std::to_string(c.max_height);
    case K_FPS: return std::to_string(c.fps);
    case K_ENCODER: return c.encoder;
    case K_CODEC: return c.live_codec;
    case K_BITRATE: return std::to_string(c.bitrate_kbps);
    case K_AAC: return std::to_string(c.aac_kbps);
    case K_ARCHIVE_CODEC: return c.archive_codec;
    case K_ARCHIVE_WINDOW: return c.archive_window_start + "-" + c.archive_window_end;
    case K_MIC: return c.mic_device;
  }
  return {};
}

void apply(Config& c, int key, const std::string& v) {
  switch (key) {
    case K_QUALITY: c.quality = v; break;
    case K_RES: c.max_height = std::atoi(v.c_str()); break;
    case K_FPS: c.fps = std::atoi(v.c_str()); break;
    case K_ENCODER: c.encoder = v; break;
    case K_CODEC: c.live_codec = v; break;
    case K_BITRATE: c.bitrate_kbps = std::atoi(v.c_str()); break;
    case K_AAC: c.aac_kbps = std::atoi(v.c_str()); break;
    case K_ARCHIVE_CODEC: c.archive_codec = v; break;
    case K_ARCHIVE_WINDOW:
      c.archive_window_start = v.substr(0, 5);
      c.archive_window_end = v.substr(6, 5);
      break;
    case K_MIC: c.mic_device = v; break;
  }
}

std::string hotkey_text(UINT vk) {
  bool c = GetKeyState(VK_CONTROL) & 0x8000, a = GetKeyState(VK_MENU) & 0x8000, s = GetKeyState(VK_SHIFT) & 0x8000,
       win = (GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000;
  std::string key;
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) key = std::string(1, (char)vk);
  else if (vk >= VK_F1 && vk <= VK_F24) key = "F" + std::to_string(vk - VK_F1 + 1);
  else if (vk == VK_HOME) key = "Home";
  else if (vk == VK_END) key = "End";
  else if (vk == VK_INSERT) key = "Insert";
  else if (vk == VK_PAUSE) key = "Pause";
  else return {};
  // Function keys can stand alone; letters need a modifier or every game would lose that key.
  if (!c && !a && !s && !win && !(vk >= VK_F1 && vk <= VK_F24)) return {};
  return std::string(c ? "Ctrl+" : "") + (a ? "Alt+" : "") + (s ? "Shift+" : "") + (win ? "Win+" : "") + key;
}

std::wstring pick_folder(HWND owner, const std::wstring& start, const wchar_t* title = L"Where should Lobby Tapes save recordings?") {
  ComPtr<IFileOpenDialog> d;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return {};
  DWORD o = 0;
  d->GetOptions(&o);
  d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
  d->SetTitle(title);
  ComPtr<IShellItem> si;
  if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&si))))
    d->SetFolder(si.Get());
  if (d->Show(owner) != S_OK) return {};
  ComPtr<IShellItem> r;
  if (FAILED(d->GetResult(&r))) return {};
  PWSTR p = nullptr;
  if (FAILED(r->GetDisplayName(SIGDN_FILESYSPATH, &p))) return {};
  std::wstring out = p;
  CoTaskMemFree(p);
  return out;
}

}  // namespace

std::wstring choose_folder(HWND owner, const std::wstring& start) { return pick_folder(owner, start); }
std::wstring choose_clip_folder(HWND owner, const std::wstring& start) { return pick_folder(owner, start, L"Where should this clip go?"); }

// ---------------------------------------------------------------- start with Windows

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool set_start_with_windows(bool on, std::string* err) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) {
    if (err) *err = "can't open the Run key";
    return false;
  }
  LONG r;
  if (on) {
    wchar_t exe[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --tray";
    r = RegSetValueExW(k, L"Lobby Tapes", 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
  } else {
    r = RegDeleteValueW(k, L"Lobby Tapes");
    if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
  }
  RegCloseKey(k);
  if (r != ERROR_SUCCESS && err) *err = "can't write the Run key";
  return r == ERROR_SUCCESS;
}

bool starts_with_windows() {
  wchar_t buf[1024];
  DWORD sz = sizeof buf;
  return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Lobby Tapes", RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS;
}

void adopt_old_start_entry() {
  if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Game Layers", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return;
  std::string err;
  if (!starts_with_windows() && !set_start_with_windows(true, &err)) { log_warn("start with Windows: {}", err); return; }
  RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Game Layers");
  log_info("start with Windows: moved over from the app's old name");
}

// ---------------------------------------------------------------- window

void SettingsWindow::create(HINSTANCE inst, const std::wstring& build, HWND parent) {
  inst_ = inst;
  child_ = parent != nullptr;
  build_ = build;
  WNDCLASSEXW wc{sizeof(wc)};
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.lpszClassName = L"LobbyTapesSettings";
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = make_app_icon(32);
  wc.hIconSm = make_app_icon(16);
  RegisterClassExW(&wc);
  if (child_)
    hwnd_ = CreateWindowExW(0, L"LobbyTapesSettings", L"Settings", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 100, 100, parent, nullptr,
                            inst, this);
  else
    hwnd_ = CreateWindowExW(0, L"LobbyTapesSettings", L"Lobby Tapes settings", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                            CW_USEDEFAULT, 1000, 720, nullptr, nullptr, inst, this);
}

void SettingsWindow::show(const Config& cfg, int page) {
  cfg_ = cfg;
  cfg_.start_with_windows = starts_with_windows();
  page_ = std::clamp(page, 0, kPageCount - 1);
  scroll_ = 0;
  saved_note_.clear();
  // Microphones, for the picker.
  mics_.clear();
  ComPtr<IMMDeviceEnumerator> en;
  ComPtr<IMMDeviceCollection> col;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) &&
      SUCCEEDED(en->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &col))) {
    UINT n = 0;
    col->GetCount(&n);
    for (UINT i = 0; i < n; ++i) {
      ComPtr<IMMDevice> d;
      ComPtr<IPropertyStore> ps;
      LPWSTR id = nullptr;
      if (FAILED(col->Item(i, &d)) || FAILED(d->GetId(&id))) continue;
      Mic m{id, L"Microphone"};
      CoTaskMemFree(id);
      PROPVARIANT v;
      PropVariantInit(&v);
      if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps)) && SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) &&
          v.vt == VT_LPWSTR)
        m.name = v.pwszVal;
      PropVariantClear(&v);
      mics_.push_back(m);
    }
  }
  if (child_) {
    InvalidateRect(hwnd_, nullptr, FALSE);  // the Library shows and places it
  } else {
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_server_text(const std::wstring& s, bool configured) {
  server_text_ = s;
  server_configured_ = configured;
  if (hwnd_ && IsWindowVisible(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_update(const std::wstring& text, bool ready, bool busy) {
  if (text == update_text_ && ready == update_ready_ && busy == update_busy_) return;
  update_text_ = text;
  update_ready_ = ready;
  update_busy_ = busy;
  if (hwnd_ && IsWindowVisible(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

float SettingsWindow::dip(int px) const { return px * 96.f / (float)GetDpiForWindow(hwnd_); }

LRESULT CALLBACK SettingsWindow::proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
  if (m == WM_NCCREATE) {
    auto* self = static_cast<SettingsWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    self->hwnd_ = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (!self) return DefWindowProcW(h, m, wp, lp);
  return guarded("settings window", [&] { return self->handle(m, wp, lp); }, LRESULT{0});
}

LRESULT SettingsWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
  switch (m) {
    case WM_CREATE: {
      BOOL dark = TRUE;
      DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof dark);
      COLORREF cap = RGB(0x0D, 0x0B, 0x1C);
      DwmSetWindowAttribute(hwnd_, 35, &cap, sizeof cap);
      return 0;
    }
    case WM_SIZE: cv_.resize(LOWORD(lp), HIWORD(lp)); InvalidateRect(hwnd_, nullptr, FALSE); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {820, 560}; return 0;
    case WM_DRAW_ON: {
      auto& on = *reinterpret_cast<Canvas*>(lp);
      std::swap(cv_, on);
      paint();
      std::swap(cv_, on);
      return 0;
    }
    case WM_PAINT: {
      if (cv_.painted_picture()) return 0;
      PAINTSTRUCT ps;
      BeginPaint(hwnd_, &ps);
      paint();
      EndPaint(hwnd_, &ps);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: capturing_ = 0; ShowWindow(hwnd_, SW_HIDE); return 0;
    case WM_MOUSEMOVE: {
      mouse_x_ = dip(GET_X_LPARAM(lp));
      mouse_y_ = dip(GET_Y_LPARAM(lp));
      if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        tracking_ = true;
      }
      if (loud_held_) { loud_to(mouse_x_); return 0; }
      const auto* h = cv_.hit_at(mouse_x_, mouse_y_);
      int id = h ? h->id : 0, arg = h ? h->arg : 0;
      if (id && (id != hover_id_ || arg != hover_arg_)) ambience().tick();
      if (id != hover_id_ || arg != hover_arg_) {
        hover_id_ = id;
        hover_arg_ = arg;
        InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) {
        SetCursor(LoadCursorW(nullptr, hover_id_ ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    case WM_MOUSELEAVE: tracking_ = false; hover_id_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: {
      SetFocus(hwnd_);  // keys (hotkey capture, Esc) come here
      const float x = dip(GET_X_LPARAM(lp));
      if (const auto* h = cv_.hit_at(x, dip(GET_Y_LPARAM(lp))); h && h->id == H_VOLUME) {
        loud_held_ = true;
        SetCapture(hwnd_);
        loud_to(x);
      }
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (std::exchange(loud_held_, false)) changed();  // let go of, wherever the mouse is
      return 0;
    case WM_LBUTTONUP:
      if (loud_held_) {
        ReleaseCapture();
        ambience().tap();  // so you hear how loud it is now
        return 0;
      }
      click(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp))); return 0;
    case WM_MOUSEWHEEL: {
      const float view = cv_.height() - 70;
      scroll_ = std::clamp(scroll_ - GET_WHEEL_DELTA_WPARAM(wp) / 120.f * 70.f, 0.f, std::max(0.f, content_h_ - view));
      InvalidateRect(hwnd_, nullptr, FALSE);
      return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
      if (capturing_) {
        if (wp == VK_ESCAPE) { capturing_ = 0; InvalidateRect(hwnd_, nullptr, FALSE); return 0; }
        if (wp == VK_CONTROL || wp == VK_MENU || wp == VK_SHIFT || wp == VK_LWIN || wp == VK_RWIN) return 0;
        std::string hk = hotkey_text((UINT)wp);
        if (!hk.empty() && parse_hotkey(hk)) {
          (capturing_ == K_HK_MARK ? cfg_.hotkey_marker : capturing_ == K_HK_TOGGLE ? cfg_.hotkey_toggle : cfg_.hotkey_library) = hk;
          capturing_ = 0;
          changed();
        } else {
          saved_note_ = L"Hold Ctrl, Alt or Shift with a letter or number (F-keys work on their own).";
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      if (wp == VK_ESCAPE) {
        if (child_) { if (on_close) on_close(); }
        else ShowWindow(hwnd_, SW_HIDE);
        return 0;
      }
      break;
  }
  return DefWindowProcW(hwnd_, m, wp, lp);
}

void SettingsWindow::loud_to(float x) {
  cfg_.sound_volume = std::clamp((int)std::lround((x - loud_at_.left) / std::max(1.f, loud_at_.right - loud_at_.left) * 100), 0, 100);
  ambience().set(cfg_.sounds, cfg_.sound_volume);  // heard at once; saved when it's let go of
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::changed() {
  if (!save_config(paths::config_file(), cfg_)) saved_note_ = L"Couldn't save settings.json";
  else saved_note_ = L"Saved";
  if (on_changed) on_changed(cfg_);
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::dropdown(int key, D2D1_RECT_F at) {
  std::vector<Opt> opts;
  if (key == K_MIC) {
    opts.push_back({"", L"Windows default microphone"});
    for (auto& m : mics_) opts.push_back({narrow(m.id), m.name});
  } else {
    opts = options(key);
  }
  HMENU menu = CreatePopupMenu();
  const std::string cur = current(cfg_, key);
  for (size_t i = 0; i < opts.size(); ++i)
    AppendMenuW(menu, MF_STRING | (opts[i].value == cur ? MF_CHECKED : 0), i + 1, opts[i].label.c_str());
  const float s = GetDpiForWindow(hwnd_) / 96.f;
  POINT p{(LONG)(at.left * s), (LONG)(at.bottom * s)};
  ClientToScreen(hwnd_, &p);
  int r = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, hwnd_, nullptr);
  DestroyMenu(menu);
  if (r > 0 && r <= (int)opts.size()) {
    apply(cfg_, key, opts[r - 1].value);
    changed();
  }
}

void SettingsWindow::click(float x, float y) {
  const auto* h = cv_.hit_at(x, y);
  if (!h) return;
  ambience().tap();
  const int k = h->arg;
  switch (h->id) {
    case H_VOLUME: break;
    case H_NAV: page_ = k; scroll_ = 0; capturing_ = 0; saved_note_.clear(); break;
    case H_DROP: dropdown(k, h->r); break;
    case H_TEMPLATE:
      if (k >= 0 && k < (int)quality_templates().size()) { apply_template(cfg_, quality_templates()[k]); changed(); }
      break;
    case H_ADVANCED: advanced_ = !advanced_; break;
    case H_HOTKEY: capturing_ = capturing_ == k ? 0 : k; saved_note_ = capturing_ ? L"Press the keys now (Esc to cancel)" : L""; break;
    case H_TOGGLE:
      switch (k) {
        case K_DISCORD: cfg_.discord_track = !cfg_.discord_track; break;
        case K_MIC_MONO: cfg_.mic_mono = !cfg_.mic_mono; break;
        case K_BADGE: cfg_.badge_enabled = !cfg_.badge_enabled; break;
        case K_SOUND: cfg_.badge_sound = !cfg_.badge_sound; break;
        case K_OTHER_GAMES: cfg_.record_other_games = !cfg_.record_other_games; break;
        case K_ARCHIVE_ON: cfg_.archive_enabled = !cfg_.archive_enabled; break;
        case K_AUTO_UPDATE: cfg_.auto_update = !cfg_.auto_update; break;
        case K_MOVING: cfg_.animations = !cfg_.animations; break;
        case K_SOUNDS: cfg_.sounds = !cfg_.sounds; break;
        case K_START_WIN: {
          std::string err;
          if (set_start_with_windows(!cfg_.start_with_windows, &err)) cfg_.start_with_windows = !cfg_.start_with_windows;
          else saved_note_ = w(err);
          break;
        }
      }
      changed();
      break;
    case H_GAME:
      if (k >= 0 && k < (int)cfg_.games.size()) { cfg_.games[k].enabled = !cfg_.games[k].enabled; changed(); }
      break;
    case H_UNIGNORE:
      if (k >= 0 && k < (int)cfg_.ignored_processes.size()) {
        cfg_.ignored_processes.erase(cfg_.ignored_processes.begin() + k);
        changed();
      }
      break;
    case H_MINUS:
    case H_PLUS: {
      const int d = h->id == H_PLUS ? 1 : -1;
      switch (k) {
        case K_PRE: cfg_.highlight_pre_s = std::clamp(cfg_.highlight_pre_s + 5 * d, 5, 120); break;
        case K_POST: cfg_.highlight_post_s = std::clamp(cfg_.highlight_post_s + 5 * d, 0, 60); break;
        case K_CAP:
        case K_ARCH_CAP: {
          int& gb = k == K_CAP ? cfg_.storage_cap_gb : cfg_.archive_cap_gb;
          const int step = gb + (d > 0 ? 0 : -1) >= 200 ? 50 : 10;
          gb = std::clamp(gb + step * d, 10, k == K_CAP ? 4000 : 20000);
          break;
        }
        case K_RETENTION: cfg_.retention_days = std::clamp(cfg_.retention_days + (cfg_.retention_days >= 14 ? 7 : 1) * d, 1, 365); break;
      }
      changed();
      break;
    }
    case H_BUTTON:
      switch (k) {
        case K_DIR: {
          auto f = pick_folder(hwnd_, paths::recordings(cfg_).wstring());
          if (!f.empty()) { cfg_.recordings_dir = narrow(f); changed(); }
          break;
        }
        case K_ARCH_DIR: {
          auto f = pick_folder(hwnd_, cfg_.archive_dir.empty() ? paths::recordings(cfg_).wstring() : widen(cfg_.archive_dir));
          if (f.empty()) break;
          std::error_code ec;
          if (fs::equivalent(f, paths::recordings(cfg_), ec)) cfg_.archive_dir.clear();  // back to one folder
          else {
            cfg_.archive_dir = narrow(f);
            if (!cfg_.archive_cap_gb) cfg_.archive_cap_gb = cfg_.storage_cap_gb;
          }
          changed();
          break;
        }
        case K_SERVER_OPEN: if (on_open_crew) on_open_crew(); break;
        case K_SELFTEST: if (on_selftest) on_selftest(); break;
        case K_FIRST_SETUP: if (on_first_setup) on_first_setup(); break;
        case K_THEME: if (on_theme) on_theme(); break;
        case K_UPDATE: if (on_update && !update_busy_) on_update(); break;
        case K_BENCH_ASK: bench_.state = BenchView::Ask; break;
        case K_BENCH_NO: bench_.state = BenchView::Idle; break;
        case K_BENCH_YES: if (on_bench_start) on_bench_start(); break;
        case K_BENCH_STOP: bench_.text = L"Stopping"; if (on_bench_stop) on_bench_stop(); break;
        case K_BENCH_USE: apply_recommended(cfg_, bench_.result, false); changed(); break;
        case K_OPEN_LOGS: ShellExecuteW(hwnd_, L"open", paths::logs().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
        case K_OPEN_DATA: ShellExecuteW(hwnd_, L"open", paths::app_data().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
      }
      break;
  }
  InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------- painting

void SettingsWindow::paint() {
  if (!cv_.begin(hwnd_)) return;
  const float W = cv_.width(), H = cv_.height();
  cv_.clear(kNight);

  // Content first (scrolls), nav on top.
  const float cx = kNav + kPad, cw = std::min(W - cx - kPad, 720.f);
  float y = 30 - scroll_;
  cv_.text(kPages[page_], {cx, y, cx + cw, y + 40}, 26, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  y += 56;

  auto label = [&](const std::wstring& l, const std::wstring& hint, float h) {
    cv_.text(l, {cx, y + (hint.empty() ? 0 : 4), cx + cw - 300, y + (hint.empty() ? h : 26)}, 15, kText);
    if (!hint.empty()) cv_.para(hint, {cx, y + 28, cx + cw - 290, y + h}, 12.5f, kMuted);
  };
  auto sep = [&](float h) {
    y += h;
    cv_.line({cx, y - 0.5f}, {cx + cw, y - 0.5f}, 0xFFFFFF, 0.06f);
  };
  auto control_box = [&](float wdt, float h) { return D2D1_RECT_F{cx + cw - wdt, y + (h - 34) / 2, cx + cw, y + (h + 34) / 2}; };
  auto pill = [&](D2D1_RECT_F r, const std::wstring& t, int id, int arg, bool accent = false) {
    const bool hov = hover_id_ == id && hover_arg_ == arg;
    if (accent) cv_.hgrad(r, kCyan, kViolet, hov ? 1.f : 0.85f, 8);
    else cv_.fill(r, hov ? kPanel2 : kPanel, 1, 8);
    cv_.stroke(r, 0xFFFFFF, hov ? 0.2f : 0.09f, 8);
    cv_.text(t, {r.left + 12, r.top, r.right - 12, r.bottom}, 13.5f, accent ? kNight : kText, 1,
             accent ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    cv_.hit(r, id, arg);
  };
  auto choice = [&](int key, const std::wstring& l, const std::wstring& hint) {
    const float h = hint.empty() ? 52 : 70;
    label(l, hint, h);
    std::wstring shown;
    if (key == K_MIC) {
      shown = L"Windows default microphone";
      for (auto& m : mics_) if (narrow(m.id) == cfg_.mic_device) shown = m.name;
    } else {
      for (auto& o : options(key)) if (o.value == current(cfg_, key)) shown = o.label;
      if (shown.empty()) shown = w(current(cfg_, key));
    }
    auto r = control_box(280, h);
    pill(r, L"", H_DROP, key);
    cv_.text(shown, {r.left + 14, r.top, r.right - 30, r.bottom}, 13.5f, kText);
    cv_.text(L"\u25be", {r.right - 26, r.top, r.right - 10, r.bottom}, 13, kMuted);
    sep(h);
  };
  auto toggle = [&](int id, int key, const std::wstring& l, const std::wstring& hint, bool on) {
    const float h = hint.empty() ? 52 : 70;
    label(l, hint, h);
    D2D1_RECT_F r{cx + cw - 50, y + h / 2 - 13, cx + cw, y + h / 2 + 13};
    if (on) cv_.hgrad(r, kCyan, kViolet, 1, 13);
    else cv_.fill(r, 0xFFFFFF, 0.14f, 13);
    cv_.circle({on ? r.right - 13 : r.left + 13, (r.top + r.bottom) / 2}, 10, kText);
    cv_.hit({cx, y, cx + cw, y + h}, id, key);
    sep(h);
  };
  auto hotkey = [&](int key, const std::wstring& l, const std::wstring& hint, const std::string& v) {
    const float h = 70;
    label(l, hint, h);
    auto r = control_box(200, h);
    const bool cap = capturing_ == key;
    pill(r, cap ? L"Press keys\u2026" : w(v), H_HOTKEY, key, cap);
    sep(h);
  };
  auto stepper = [&](int key, const std::wstring& l, const std::wstring& hint, const std::wstring& v) {
    const float h = hint.empty() ? 52 : 70;
    label(l, hint, h);
    auto r = control_box(200, h);
    pill({r.left, r.top, r.left + 38, r.bottom}, L"\u2212", H_MINUS, key);
    cv_.text(v, {r.left + 40, r.top, r.right - 40, r.bottom}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    pill({r.right - 38, r.top, r.right, r.bottom}, L"+", H_PLUS, key);
    sep(h);
  };
  auto button = [&](int key, const std::wstring& l, const std::wstring& hint, const std::wstring& b, bool accent = false) {
    const float h = hint.empty() ? 52 : 70;
    label(l, hint, h);
    pill(control_box(std::max(140.f, cv_.text_width(b, 13.5f) + 40), h), b, H_BUTTON, key, accent);
    sep(h);
  };
  auto info = [&](const std::wstring& l, const std::wstring& v) {
    cv_.text(l, {cx, y, cx + 220, y + 40}, 14, kMuted);
    cv_.text(v, {cx + 220, y, cx + cw, y + 40}, 14, kText);
    y += 40;
  };
  auto heading = [&](const std::wstring& t) {
    y += 14;
    cv_.text(t, {cx, y, cx + cw, y + 26}, 13, kCyan, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    y += 32;
  };

  switch (page_) {
    case 0: {  // Recording
      cv_.text(L"Pick your quality", {cx, y, cx + cw, y + 30}, 19, kText, 1, DWRITE_FONT_WEIGHT_BOLD);
      cv_.text(L"Lowest to highest. Open Advanced for the full set of encoder options.", {cx, y + 30, cx + cw, y + 52}, 13.5f, kMuted);
      y += 64;
      // Not sure which one? The PC test records a short made-up match and picks.
      {
        const auto st = bench_.state;
        const bool has = !bench_.result.template_id.empty();
        const QualityTemplate* cur = matching_template(cfg_);
        const std::string& old_codec = bench_.result.archive_codec;  // for shrinking old matches
        const bool in_use = has && cur && bench_.result.template_id == cur->id && (old_codec.empty() || old_codec == cfg_.archive_codec);
        const std::wstring detail = widen(bench_details(bench_.result)), detail2 = widen(bench_archive_text(bench_.result));
        auto lines = [&](const std::wstring& t) { return t.empty() ? 0.f : 18.f * std::ceil(cv_.text_width(t, 13) * 1.04f / (cw - 44)); };
        const float hh = st == BenchView::Idle ? 72.f : st == BenchView::Ask ? 128.f : st == BenchView::Running ? 96.f
                         : 98.f + lines(detail) + (detail2.empty() ? 0.f : 6.f + lines(detail2));
        D2D1_RECT_F r{cx, y, cx + cw, y + hh};
        cv_.fill(r, kPanel, 1, 14);
        cv_.hgrad({r.left, r.top + 14, r.left + 3, r.bottom - 14}, kCyan, kViolet, 1, 1.5f);
        cv_.stroke(r, 0xFFFFFF, 0.08f, 14);
        const float lx = r.left + 22, rx = r.right - 18;
        auto btn = [&](float right, float top, const std::wstring& t, int key, bool accent) {
          const float bw = cv_.text_width(t, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD) + 36;
          pill({right - bw, top, right, top + 34}, t, H_BUTTON, key, accent);
          return right - bw - 10;
        };
        if (st == BenchView::Idle) {
          cv_.text(L"Not sure? Let your PC decide", {lx, r.top + 13, rx - 170, r.top + 37}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
          cv_.text(has ? L"Last test: " + widen(bench_headline(bench_.result)) : std::wstring(L"A short test finds the best quality it can handle."),
                   {lx, r.top + 37, rx - 170, r.top + 58}, 13, kMuted);
          btn(rx, r.top + 19, has ? L"Test again" : L"Test my PC", K_BENCH_ASK, !has);
        } else if (st == BenchView::Ask) {
          cv_.text(L"Is it OK to run a quick test?", {lx, r.top + 13, rx, r.top + 37}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
          cv_.para(L"It records a short made-up video, then tries shrinking it. That takes less than a minute and keeps your PC busy. "
                   L"The video is deleted straight after, and nothing leaves your PC. Close any game first.",
                   {lx, r.top + 38, rx, r.top + 78}, 13, kMuted);
          const float left = btn(rx, r.bottom - 46, L"Yes, test my PC", K_BENCH_YES, true);
          btn(left, r.bottom - 46, L"Not now", K_BENCH_NO, false);
        } else if (st == BenchView::Running) {
          cv_.text(L"Testing your PC", {lx, r.top + 13, rx - 110, r.top + 37}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
          cv_.text(bench_.text, {lx, r.top + 37, rx - 110, r.top + 58}, 13, kMuted);
          btn(rx, r.top + 17, L"Stop", K_BENCH_STOP, false);
          D2D1_RECT_F bar{lx, r.bottom - 24, rx, r.bottom - 18};
          cv_.fill(bar, 0xFFFFFF, 0.10f, 3);
          const float full = bar.right - bar.left, len = std::max(6.f, full * (float)std::clamp(bench_.done, 0.0, 1.0));
          cv_.hgrad({bar.left, bar.top, bar.left + len, bar.bottom}, kCyan, kViolet, 1, 3);
        } else {
          cv_.text(widen(bench_headline(bench_.result)), {lx, r.top + 13, rx, r.top + 37}, 15,
                   has && !bench_.result.struggles ? kGreen : kGold, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
          cv_.para(detail, {lx, r.top + 39, rx, r.top + 41 + lines(detail)}, 13, kMuted);
          if (!detail2.empty()) cv_.para(detail2, {lx, r.top + 45 + lines(detail), rx, r.bottom - 48}, 13, kMuted);
          float left = rx;
          if (in_use) {
            cv_.text(L"In use", {rx - 90, r.bottom - 46, rx - 4, r.bottom - 12}, 13.5f, kGreen, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                     DWRITE_TEXT_ALIGNMENT_TRAILING);
            left = rx - 90;
          } else if (has) {
            for (auto& t : quality_templates())
              if (bench_.result.template_id == t.id) left = btn(rx, r.bottom - 46, old_codec.empty() ? L"Use " + widen(t.name) : std::wstring(L"Use these settings"), K_BENCH_USE, true);
          }
          btn(left, r.bottom - 46, L"Test again", K_BENCH_ASK, false);
        }
        y += hh + 18;
      }
      cv_.text(L"QUALITY TEMPLATE", {cx, y, cx + cw, y + 20}, 12, kMuted, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
      y += 28;
      const auto& tpl = quality_templates();
      const QualityTemplate* on = matching_template(cfg_);
      const UINT32 colours[] = {0x34D399, kCyan, kViolet, kPink, kGold};
      const float gap = 10, card_w = (cw - gap * (tpl.size() - 1)) / tpl.size(), card_h = 128;
      for (size_t i = 0; i < tpl.size(); ++i) {
        const auto& t = tpl[i];
        const UINT32 c = colours[i % 5];
        D2D1_RECT_F r{cx + i * (card_w + gap), y, cx + i * (card_w + gap) + card_w, y + card_h};
        const bool sel = on == &t, hov = hover_id_ == H_TEMPLATE && hover_arg_ == (int)i;
        cv_.fill(r, sel ? kPanel2 : kPanel, 1, 14);
        cv_.stroke(r, sel ? c : 0xFFFFFF, sel ? 0.9f : (hov ? 0.22f : 0.08f), 14, sel ? 1.5f : 1.f);
        cv_.fill({r.left + 14, r.top + 12, r.right - 14, r.top + 16}, c, sel ? 1.f : 0.45f, 2);
        cv_.text(widen(t.name), {r.left + 14, r.top + 24, r.right - 8, r.top + 48}, 15, c, 1, DWRITE_FONT_WEIGHT_BOLD);
        const std::wstring res = t.max_height ? std::format(L"{}p", t.max_height) : std::wstring(L"Match game");
        cv_.para(std::format(L"{} \u00b7 {} fps", res, t.fps), {r.left + 14, r.top + 50, r.right - 8, r.top + 86}, 12.5f, kText);
        cv_.para(std::format(L"{} Mbps \u00b7 ~{:.1f} GB/h", t.kbps / 1000, gb_per_hour(t.kbps)),
                 {r.left + 14, r.top + 88, r.right - 8, r.bottom - 6}, 12, kMuted);
        cv_.hit(r, H_TEMPLATE, (int)i);
      }
      y += card_h + 14;
      {
        const int kbps = cfg_.bitrate_kbps ? cfg_.bitrate_kbps : auto_bitrate_kbps(cfg_.quality, 1920, 1080, cfg_.fps);
        const std::wstring res = cfg_.max_height ? std::format(L"{}p", cfg_.max_height) : std::wstring(L"the game's own size");
        std::wstring line = std::format(L"{} \u00b7 about {:.1f} GB per hour at {:g} Mbps \u00b7 {} \u00b7 {} fps",
                                        on ? widen(on->name) : std::wstring(L"Custom"), gb_per_hour(kbps), kbps / 1000.0, res, cfg_.fps);
        if (!cfg_.bitrate_kbps) line += L" (automatic bit rate, shown for 1080p)";
        cv_.text(line, {cx, y, cx + cw, y + 22}, 13, on ? kText : kGold);
        y += 34;
      }
      // Advanced encoding: everything the templates set, and more.
      {
        D2D1_RECT_F r{cx, y, cx + cw, y + 50};
        const bool hov = hover_id_ == H_ADVANCED;
        cv_.fill(r, hov ? kPanel2 : kPanel, 1, 12);
        cv_.stroke(r, 0xFFFFFF, 0.08f, 12);
        cv_.text(L"Advanced encoding", {r.left + 18, r.top, r.right - 40, r.bottom}, 15, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        cv_.text(advanced_ ? L"\u25b4" : L"\u25be", {r.right - 34, r.top, r.right - 12, r.bottom}, 16, kCyan);
        cv_.hit(r, H_ADVANCED, 0);
        y += 62;
      }
      if (advanced_) {
        choice(K_RES, L"Resolution", L"Bigger games are scaled down to this on the graphics card.");
        choice(K_FPS, L"Frame rate", L"Recording above 60 fps makes big files. The game itself is not limited.");
        choice(K_BITRATE, L"Bit rate", L"Automatic picks one from your resolution, frame rate and quality.");
        choice(K_QUALITY, L"Automatic bit rate level", L"Only used when the bit rate is Automatic.");
        choice(K_CODEC, L"Video format", L"H.264 plays on anything. HEVC and AV1 need less space.");
        choice(K_ENCODER, L"Encoder", L"NVENC records on the graphics card with almost no effect on your frame rate.");
      }
      heading(L"WHILE YOU PLAY");
      toggle(H_TOGGLE, K_BADGE, L"Show a badge when a moment is marked", L"A small pill at the top of the screen for 2 seconds.", cfg_.badge_enabled);
      toggle(H_TOGGLE, K_SOUND, L"Play a chime when a moment is marked", L"Useful in exclusive fullscreen, where the badge can't show.", cfg_.badge_sound);
      break;
    }
    case 1:  // Audio
      cv_.para(L"Every recording has five audio tracks you can mix later: everything, your mic, Discord, the game, and "
               L"the rest of your PC. Most players play the first track.",
               {cx, y, cx + cw, y + 50}, 13.5f, kMuted);
      y += 60;
      choice(K_MIC, L"Microphone", L"Recorded on its own track, so you can turn it down later.");
      toggle(H_TOGGLE, K_MIC_MONO, L"Treat my mic as mono",
             L"For mics that only come out of one ear, or go missing in clips. Your voice goes equally into both ears.",
             cfg_.mic_mono);
      choice(K_AAC, L"Audio quality", L"160 kb/s per track is plenty for voice and game sound.");
      break;
    case 2:  // Hotkeys & markers
      hotkey(K_HK_MARK, L"Mark a moment", L"Adds a marker and makes a highlight around it.", cfg_.hotkey_marker);
      hotkey(K_HK_TOGGLE, L"Pause or resume auto-recording", L"For games you don't want recorded right now.", cfg_.hotkey_toggle);
      hotkey(K_HK_LIB, L"Open the Library", L"", cfg_.hotkey_library);
      heading(L"HIGHLIGHTS");
      stepper(K_PRE, L"Seconds before a big moment", L"Kills, multikills and your own marks.", std::format(L"{} s", cfg_.highlight_pre_s));
      stepper(K_POST, L"Seconds after", L"", std::format(L"{} s", cfg_.highlight_post_s));
      break;
    case 3: {  // Games
      cv_.para(L"Games with a game pack get automatic markers (kills, objectives, wins). Other games are still recorded "
               L"and named from the game's own files; use your marker hotkey for those.",
               {cx, y, cx + cw, y + 50}, 13.5f, kMuted);
      y += 60;
      heading(L"GAME PACKS");
      for (int i = 0; i < (int)cfg_.games.size(); ++i) {
        const auto& g = cfg_.games[i];
        const auto* pk = packs::find(g.id);
        toggle(H_GAME, i, w(g.name),
               L"Records " + w(g.process) + (pk ? L" \u00b7 markers from " + w(pk->events) : L" with automatic markers"),
               g.enabled);
      }
      heading(L"EVERYTHING ELSE");
      toggle(H_TOGGLE, K_OTHER_GAMES, L"Record other games too",
             L"Any full-screen or borderless game. Desktop apps and browsers are never recorded.", cfg_.record_other_games);
      if (!cfg_.ignored_processes.empty()) {
        heading(L"NEVER RECORD");
        for (int i = 0; i < (int)cfg_.ignored_processes.size(); ++i) {
          label(w(cfg_.ignored_processes[i]), L"", 52);
          pill(control_box(120, 52), L"Allow again", H_UNIGNORE, i);
          sep(52);
        }
      } else {
        cv_.para(L"To stop a game being recorded, use \"Never record this game\" in the tray menu while it's running.",
                 {cx, y + 10, cx + cw, y + 50}, 12.5f, kMuted);
        y += 50;
      }
      break;
    }
    case 4:  // Storage
      button(K_DIR, L"Recordings folder", w(narrow(paths::recordings(cfg_).wstring())), L"Change\u2026");
      stepper(K_CAP, L"Storage cap", cfg_.archive_dir.empty() ? L"When recordings pass this, the oldest unkept ones are removed first." : L"When recordings pass this, the oldest unkept ones move to the archive.",
              std::format(L"{} GB", cfg_.storage_cap_gb));
      button(K_ARCH_DIR, L"Archive folder", cfg_.archive_dir.empty() ? L"None: old recordings stay in the recordings folder." : w(cfg_.archive_dir), cfg_.archive_dir.empty() ? L"Choose\u2026" : L"Change\u2026");
      if (!cfg_.archive_dir.empty())
        stepper(K_ARCH_CAP, L"Archive cap", L"When the archive passes this, its oldest unkept recordings are removed.",
                cfg_.archive_cap_gb ? std::format(L"{} GB", cfg_.archive_cap_gb) : std::wstring(L"Shared"));
      stepper(K_RETENTION, L"Keep full quality for", L"After this, recordings are compressed overnight (if turned on below).",
              std::format(L"{} day{}", cfg_.retention_days, cfg_.retention_days == 1 ? L"" : L"s"));
      heading(L"NIGHT-TIME COMPRESSION");
      toggle(H_TOGGLE, K_ARCHIVE_ON, L"Compress old recordings", L"Runs while you're away. Saves 60\u201380% of the space.", cfg_.archive_enabled);
      choice(K_ARCHIVE_CODEC, L"Compress to", L"Test my PC, on the Recording page, finds the best one for this PC.");
      choice(K_ARCHIVE_WINDOW, L"When", L"Only runs if the PC is idle and no game is open.");
      break;
    case 5:  // Crew Clips
      cv_.para(server_text_.empty() ? L"Not connected." : server_text_, {cx, y, cx + cw, y + 44}, 14.5f, kText);
      y += 54;
      if (server_configured_) button(K_SERVER_OPEN, L"Your crew account", L"Your name, password, PCs and signing out are on the Crew page.", L"Open", true);
      else button(K_SERVER_OPEN, L"Connect with your crew", L"Paste the invite a friend sent you, or the line your own server shows.", L"Connect\u2026", true);
      break;
    case 6:  // About
      info(L"Version", build_);
      button(K_UPDATE, L"Updates", update_text_, update_ready_ ? L"Restart to update" : L"Look now", update_ready_);
      toggle(H_TOGGLE, K_AUTO_UPDATE, L"Update by itself", L"Gets new versions in the background, never while you play, and installs them when you're not using it.", cfg_.auto_update);
      toggle(H_TOGGLE, K_START_WIN, L"Start with Windows", L"Starts quietly in the tray so games are never missed.", cfg_.start_with_windows);
      button(K_FIRST_SETUP, L"First setup", L"The walk through the forest: tests this PC and asks for your folders, space and crew again.", L"Go again");
      button(K_SELFTEST, L"Check this PC", L"Runs the self-test: encoder, capture, audio, MP4 conversion.", L"Run self-test");
      button(K_OPEN_LOGS, L"Logs", L"lobbytapes.log and crash.log, if something went wrong.", L"Open logs");
      button(K_OPEN_DATA, L"Settings and app data", w(narrow(paths::app_data().wstring())), L"Open folder");
      break;
    case 7:  // Look
      button(K_THEME, L"Theme", theme_text_.empty() ? L"Low performance: nothing moves, your PC keeps its power for the game." : theme_text_, L"Change theme", true);
      toggle(H_TOGGLE, K_MOVING, L"Moving pictures", L"The theme moves while you use this window. During a game it always stands still.", cfg_.animations);
      toggle(H_TOGGLE, K_SOUNDS, L"Sounds", L"Every page of a theme has its own quiet sound, and buttons give a soft tap. Only while you use this window, never during a game or a video.", cfg_.sounds);
      if (cfg_.sounds) {
        const float h = 70, mid = y + h / 2;
        label(L"Volume", L"Only of these sounds. Your recordings play as loud as always.", h);
        loud_at_ = {cx + cw - 236, mid - 4, cx + cw - 58, mid + 4};
        const float e = loud_at_.left + (loud_at_.right - loud_at_.left) * cfg_.sound_volume / 100.f;
        cv_.fill(loud_at_, 0xFFFFFF, 0.14f, 4);
        if (e > loud_at_.left + 4) cv_.hgrad({loud_at_.left, loud_at_.top, e, loud_at_.bottom}, kCyan, kViolet, 1, 4);
        cv_.circle({e, mid}, loud_held_ || hover_id_ == H_VOLUME ? 11.f : 10.f, kText);
        cv_.text(std::format(L"{}%", cfg_.sound_volume), {cx + cw - 46, mid - 13, cx + cw, mid + 13}, 14.5f, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
        cv_.hit({loud_at_.left - 12, mid - 18, loud_at_.right + 12, mid + 18}, H_VOLUME, K_VOLUME);
        sep(h);
      }
      break;
  }
  content_h_ = y + scroll_ + 30;

  // Nav
  cv_.fill({0, 0, kNav, H}, kPanel);
  draw_mark(cv_.rt(), {22, 22, 62, 62});
  cv_.text(L"Settings", {70, 26, kNav - 10, 58}, 19, kText, 1, DWRITE_FONT_WEIGHT_SEMI_BOLD);
  for (int at = 0; at < kPageCount; ++at) {
    const int i = kOrder[at];
    D2D1_RECT_F r{12, 88.f + at * 44, kNav - 12, 88.f + at * 44 + 38};
    const bool on = page_ == i, hov = hover_id_ == H_NAV && hover_arg_ == i;
    if (on) cv_.fill(r, kPanel2, 1, 8);
    else if (hov) cv_.fill(r, kPanel2, 0.6f, 8);
    if (on) cv_.hgrad({r.left, r.top + 9, r.left + 3, r.bottom - 9}, kCyan, kViolet, 1, 1.5f);
    cv_.text(kPages[i], {r.left + 16, r.top, r.right - 8, r.bottom}, 14.5f, on ? kText : kMuted);
    cv_.hit(r, H_NAV, i);
  }
  cv_.text(build_, {16, H - 40, kNav - 10, H - 16}, 11.5f, kMuted);
  if (!saved_note_.empty()) {
    const float tw = cv_.text_width(saved_note_, 13) + 28;
    D2D1_RECT_F r{W - kPad - tw, H - 50, W - kPad, H - 18};
    cv_.fill(r, kPanel2, 0.95f, 16);
    cv_.text(saved_note_, r, 13, saved_note_ == L"Saved" ? kGreen : kGold, 1, DWRITE_FONT_WEIGHT_NORMAL,
             DWRITE_TEXT_ALIGNMENT_CENTER);
  }
  cv_.end();
}

}  // namespace gl::ui
