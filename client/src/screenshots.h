#pragma once
#include <windows.h>
#include "gl/util.h"

namespace gl {
// Saves PNGs of the Library and every Settings page, using sample matches.
int run_screenshots(HINSTANCE inst, const fs::path& out_dir);
// Only the first setup: every page, and some moments of walking between them (when the film is there).
// Goes through the first setup with real clicks, every route. Prints and logs what happened.
int run_setup_clicks(HINSTANCE inst, const fs::path& media);
int run_setup_shots(HINSTANCE inst, const fs::path& out_dir, const fs::path& media);
}
