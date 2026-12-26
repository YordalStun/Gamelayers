#pragma once
#include <filesystem>
#include <functional>
#include <string>

namespace gl {

// Fetches a theme from GitHub (only a warning when that can't be reached), and plays it behind the pages.
void check_themes(const std::filesystem::path& where, const std::function<void(bool ok, const std::string& what, bool required)>& check);

}  // namespace gl
