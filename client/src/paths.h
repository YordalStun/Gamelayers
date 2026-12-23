#pragma once
#include "gl/config.h"
#include "gl/util.h"

namespace gl::paths {
fs::path app_data();          // %LOCALAPPDATA%\LobbyTapes
fs::path logs();              // ...\logs
fs::path config_file();       // ...\config.json
fs::path recordings(const Config& c);  // config value or %USERPROFILE%\Videos\LobbyTapes\recordings
fs::path exe_dir();
}
