#pragma once
#include <functional>
#include <string>
#include "gl/util.h"

namespace gl {
// Part of the self-test: a made-up game talks to us in every way game packs know. `check(ok, what, required)`.
void check_packs(const fs::path& where, const std::function<void(bool, const std::string&, bool)>& check);
}  // namespace gl
