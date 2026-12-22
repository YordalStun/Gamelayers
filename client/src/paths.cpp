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

fs::path app_data() {
  fs::path p = known(FOLDERID_LocalAppData);
  if (p.empty()) p = fs::temp_directory_path();
  p /= L"GameLayers";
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
    p = known(FOLDERID_Videos);
    if (p.empty()) p = known(FOLDERID_Profile) / L"Videos";
    p = p / L"GameLayers" / L"recordings";
  }
  std::error_code ec;
  fs::create_directories(p, ec);
  return p;
}

fs::path exe_dir() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
  return fs::path(std::wstring(buf, n)).parent_path();
}

}  // namespace gl::paths
