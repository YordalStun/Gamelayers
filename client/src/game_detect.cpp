#include "game_detect.h"
#include <psapi.h>
#include <algorithm>
#include <format>
#include <vector>
#include "gl/games.h"
#include "gl/util.h"

namespace gl {
namespace {

// True if the process has a 3D API loaded. If Windows won't let us look
// (anti-cheat protects many games), assume it does.
bool uses_3d(DWORD pid) {
  HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
  if (!p) return true;
  std::vector<HMODULE> mods(1024);
  DWORD need = 0;
  bool found = false;
  if (EnumProcessModulesEx(p, mods.data(), (DWORD)(mods.size() * sizeof(HMODULE)), &need, LIST_MODULES_ALL)) {
    const size_t n = std::min<size_t>(mods.size(), need / sizeof(HMODULE));
    for (size_t i = 0; i < n && !found; ++i) {
      wchar_t name[MAX_PATH];
      if (!GetModuleBaseNameW(p, mods[i], name, MAX_PATH)) continue;
      std::wstring l = name;
      std::transform(l.begin(), l.end(), l.begin(), ::towlower);
      found = l == L"d3d11.dll" || l == L"d3d12.dll" || l == L"d3d9.dll" || l == L"vulkan-1.dll" || l == L"opengl32.dll";
    }
  } else {
    found = true;
  }
  CloseHandle(p);
  return found;
}

std::string version_string(const std::wstring& file, const wchar_t* key) {
  DWORD h = 0, sz = GetFileVersionInfoSizeW(file.c_str(), &h);
  if (!sz) return {};
  std::vector<BYTE> buf(sz);
  if (!GetFileVersionInfoW(file.c_str(), 0, sz, buf.data())) return {};
  struct Lang { WORD lang, cp; }* langs = nullptr;
  UINT len = 0;
  std::vector<std::wstring> tries;
  if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&langs, &len) && len >= sizeof(Lang))
    for (UINT i = 0; i < len / sizeof(Lang); ++i)
      tries.push_back(std::format(L"\\StringFileInfo\\{:04x}{:04x}\\{}", langs[i].lang, langs[i].cp, key));
  tries.push_back(std::format(L"\\StringFileInfo\\040904b0\\{}", key));
  tries.push_back(std::format(L"\\StringFileInfo\\040904e4\\{}", key));
  for (auto& t : tries) {
    wchar_t* v = nullptr;
    UINT vl = 0;
    if (VerQueryValueW(buf.data(), t.c_str(), (void**)&v, &vl) && v && vl > 1) return narrow(std::wstring(v, vl - 1));
  }
  return {};
}

}  // namespace

std::wstring exe_path_of(DWORD pid) {
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!p) return {};
  wchar_t buf[MAX_PATH * 2];
  DWORD n = MAX_PATH * 2;
  std::wstring out;
  if (QueryFullProcessImageNameW(p, 0, buf, &n)) out.assign(buf, n);
  CloseHandle(p);
  return out;
}

std::optional<OtherGame> foreground_game(const Config& cfg, const KnownFn& known) {
  HWND fg = GetForegroundWindow();
  if (!fg || IsIconic(fg) || !IsWindowVisible(fg)) return std::nullopt;
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  if (!pid || pid == GetCurrentProcessId()) return std::nullopt;
  wchar_t cls[64] = {};
  GetClassNameW(fg, cls, 64);
  const std::wstring c = cls;
  if (c == L"Progman" || c == L"WorkerW" || c == L"Shell_TrayWnd" || c == L"Windows.UI.Core.CoreWindow")
    return std::nullopt;
  // Full-screen or borderless: the window covers its whole monitor.
  RECT wr;
  GetWindowRect(fg, &wr);
  MONITORINFO mi{sizeof mi};
  if (!GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &mi)) return std::nullopt;
  const RECT& m = mi.rcMonitor;
  const bool full = wr.left <= m.left + 2 && wr.top <= m.top + 2 && wr.right >= m.right - 2 && wr.bottom >= m.bottom - 2;
  wchar_t title[256] = {};
  GetWindowTextW(fg, title, 256);
  // With a game pack we know that it's a game, so it may have a window of its own.
  RECT inside{};
  GetClientRect(fg, &inside);
  const bool big = inside.right >= 640 && inside.bottom >= 360;
  if (!full && !(known && big)) return std::nullopt;

  const std::wstring path = exe_path_of(pid);
  if (path.empty()) return std::nullopt;
  const std::string exe = narrow(fs::path(path).filename().wstring());
  if (games::is_never_a_game(exe)) return std::nullopt;
  for (auto& i : cfg.ignored_processes)
    if (to_lower(i) == to_lower(exe)) return std::nullopt;
  for (auto& g : cfg.games)
    if (to_lower(g.process) == to_lower(exe)) return std::nullopt;  // has a game pack (on or off)
  static std::pair<std::wstring, std::string> steam;  // this runs every second while a game is in front
  if (steam.first != path) steam = {path, games::steam_name(path)};
  const bool has_pack = known && known(exe, narrow(title), steam.second);
  if (!has_pack && steam.second.empty() && games::is_app_window(narrow(c), IsZoomed(fg), (GetWindowLongPtrW(fg, GWL_STYLE) & WS_CAPTION) == WS_CAPTION))
    return std::nullopt;
  if (!has_pack && (!full || !uses_3d(pid))) return std::nullopt;

  OtherGame o;
  o.pid = pid;
  o.hwnd = fg;
  o.exe = exe;
  o.name = games::display_name(version_string(path, L"FileDescription"), version_string(path, L"ProductName"),
                               narrow(title), exe);
  o.id = games::slug(o.name);
  o.path = path;
  o.title = narrow(title);
  if (!steam.second.empty()) o.name = steam.second;
  if (!has_pack && games::is_tool(o.name)) return std::nullopt;
  return o;
}

}  // namespace gl
