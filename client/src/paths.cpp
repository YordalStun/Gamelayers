#include "paths.h"
#include <windows.h>
#include <shlobj.h>

namespace gl::paths {

static fs::path known(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  fs::path out;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
  CoTaskMemFree(p);
  return out;
}

// Both folders are decided once per run (see take_over_folder), so nothing moves while the app is open.
fs::path app_data() {
  static const fs::path p = [] {
    fs::path base = known(FOLDERID_LocalAppData);
    if (base.empty()) base = fs::temp_directory_path();
    return take_over_folder(base / L"GameLayers", base / L"LobbyTapes", L"config.json");
  }();
  std::error_code ec;
  fs::create_directories(p, ec);
  return p;
}

fs::path logs() {
  auto p = app_data() / L"logs";
  std::error_code ec;
  fs::create_directories(p, ec);
  return p;
}

fs::path config_file() { return app_data() / L"config.json"; }

fs::path recordings(const Config& c) {
  fs::path p;
  if (!c.recordings_dir.empty()) p = widen(c.recordings_dir);
  else {
    static const fs::path standard = [] {
      fs::path v = known(FOLDERID_Videos);
      if (v.empty()) v = known(FOLDERID_Profile) / L"Videos";
      const fs::path was = v / L"GameLayers" / L"recordings";
      const fs::path use = take_over_folder(was, v / L"LobbyTapes" / L"recordings");
      std::error_code ec;
      fs::remove(was.parent_path(), ec);  // only if nothing else is in it
      return use;
    }();
    p = standard;
  }
  std::error_code ec;
  fs::create_directories(p, ec);
  return p;
}

fs::path archive(const Config& c) {
  if (c.archive_dir.empty()) return {};
  const fs::path p = widen(c.archive_dir);
  std::error_code ec;
  fs::create_directories(p, ec);
  if (!fs::is_directory(p, ec) || fs::equivalent(p, recordings(c), ec)) return {};
  return p;
}

std::vector<fs::path> matches(const Config& c) {
  std::vector<fs::path> v{recordings(c)};
  if (auto a = archive(c); !a.empty()) v.push_back(a);
  return v;
}

fs::path exe_dir() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
  return fs::path(std::wstring(buf, n)).parent_path();
}

}  // namespace gl::paths
