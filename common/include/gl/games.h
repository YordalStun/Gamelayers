#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gl::games {

// Apps that go full-screen but aren't games: never auto-recorded.
// `exe` is the file name, any case ("chrome.exe").
bool is_never_a_game(std::string_view exe);
// The same by name, for tools whose exe could be anything ("Crosshair X").
bool is_tool(std::string_view name);
// An ordinary program, from its window alone: one built on Chrome (Claude, Notion, a hundred others; they
// all draw in 3D), or a window with a title bar that's only maximised. On a screen without a taskbar
// that covers everything, just like a game. Steam games and games with a pack don't get asked.
bool is_app_window(std::string_view window_class, bool maximised, bool title_bar);

// A tidy display name for a game without a game pack, from the exe's
// version info (FileDescription, ProductName), its window title and file
// name, in that order of preference. "DeepRock-Win64-Shipping.exe" with no
// version info becomes "DeepRock".
std::string display_name(std::string_view description, std::string_view product, std::string_view title,
                         std::string_view exe);

// Folder-safe id from a name: "Deep Rock Galactic" -> "deeprockgalactic".
std::string slug(std::string_view name);

// The game's official name, when `exe_path` lies in a Steam library
// (...\\steamapps\\common\\<folder>\\...): read from the appmanifest there that
// names the folder. Empty when it isn't a Steam game.
std::string steam_name(const std::filesystem::path& exe_path);
// The name inside one appmanifest_*.acf, if it belongs to `folder`.
std::string manifest_name(std::string_view acf, std::string_view folder);

// Every game's own funny lines for its recordings (game_lines.inc), or empty.
struct Lines {
  std::vector<std::string_view> names;  // the game, then others that share the lines
  std::vector<std::string_view> lines;
};
const std::vector<Lines>& all_lines();
const Lines* lines_for(std::string_view game);

// What to call this many recordings of a game: "45 Rush B meetings", "First of
// many Rush B meetings", and "45 recordings" for a game without lines. `day`
// counts days: every day has another line, and all come round.
std::string recordings_text(std::string_view game, int count, int64_t day);

}  // namespace gl::games
