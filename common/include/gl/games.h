#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace gl::games {

// Apps that go full-screen but aren't games: never auto-recorded.
// `exe` is the file name, any case ("chrome.exe").
bool is_never_a_game(std::string_view exe);

// A tidy display name for a game without a game pack, from the exe's
// version info (FileDescription, ProductName), its window title and file
// name, in that order of preference. "DeepRock-Win64-Shipping.exe" with no
// version info becomes "DeepRock".
std::string display_name(std::string_view description, std::string_view product, std::string_view title,
                         std::string_view exe);

// Folder-safe id from a name: "Deep Rock Galactic" -> "deeprockgalactic".
std::string slug(std::string_view name);

}  // namespace gl::games
