#pragma once
#include <windows.h>
#include <optional>
#include <string>

namespace gl {
struct Hotkey { UINT mods = 0; UINT vk = 0; };
// "Ctrl+Alt+M", "Ctrl+Shift+F9" -> RegisterHotKey arguments.
std::optional<Hotkey> parse_hotkey(const std::string& s);
bool register_hotkey(HWND w, int id, const std::string& spec);
}
