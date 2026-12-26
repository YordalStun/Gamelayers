#pragma once
#include <functional>
#include <string>
#include "gl/util.h"

namespace gl {
// Part of the self-test: makes clips from made-up recordings whose pictures and tones tell
// which moment of which video ended up where. `check(ok, what, required)`.
// `windows`: also the editor itself, in a window that's clicked through.
void check_clips(const fs::path& where, bool windows, const std::function<void(bool, const std::string&, bool)>& check);
}  // namespace gl
