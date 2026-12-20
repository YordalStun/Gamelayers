#pragma once
#include <windows.h>
#include "gl/util.h"

namespace gl {
// Saves PNGs of the Library and every Settings page, using sample matches.
int run_screenshots(HINSTANCE inst, const fs::path& out_dir);
}
