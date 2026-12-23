#pragma once
#include "gl/config.h"
#include "gl/util.h"

namespace gl::paths {
fs::path app_data();          // %LOCALAPPDATA%\LobbyTapes
fs::path logs();              // ...\logs
fs::path config_file();       // ...\config.json
fs::path recordings(const Config& c);  // config value or %USERPROFILE%\Videos\LobbyTapes\recordings
fs::path archive(const Config& c);     // where old matches go; empty: nowhere else (none chosen, or that drive isn't there)
std::vector<fs::path> matches(const Config& c);  // both, for everything that lists matches
fs::path exe_dir();
}
