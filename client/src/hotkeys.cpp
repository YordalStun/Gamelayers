#include "hotkeys.h"
#include <sstream>
#include "gl/log.h"
#include "gl/util.h"

namespace gl {

std::optional<Hotkey> parse_hotkey(const std::string& spec) {
  Hotkey h;
  std::stringstream ss(spec);
  std::string part;
  while (std::getline(ss, part, '+')) {
    std::string p = to_lower(trim(part));
    if (p == "ctrl" || p == "control") h.mods |= MOD_CONTROL;
    else if (p == "alt") h.mods |= MOD_ALT;
    else if (p == "shift") h.mods |= MOD_SHIFT;
    else if (p == "win") h.mods |= MOD_WIN;
    else if (p.size() == 1 && std::isalnum((unsigned char)p[0])) h.vk = (UINT)std::toupper((unsigned char)p[0]);
    else if (p.size() >= 2 && p[0] == 'f' && std::isdigit((unsigned char)p[1])) {
      int n = std::atoi(p.c_str() + 1);
      if (n < 1 || n > 24) return std::nullopt;
      h.vk = VK_F1 + n - 1;
    } else if (p == "home") h.vk = VK_HOME;
    else if (p == "end") h.vk = VK_END;
    else if (p == "insert") h.vk = VK_INSERT;
    else if (p == "pause") h.vk = VK_PAUSE;
    else return std::nullopt;
  }
  if (!h.vk) return std::nullopt;
  h.mods |= MOD_NOREPEAT;
  return h;
}

bool register_hotkey(HWND w, int id, const std::string& spec) {
  auto h = parse_hotkey(spec);
  if (!h) { log_warn("hotkey '{}' not understood", spec); return false; }
  if (!RegisterHotKey(w, id, h->mods, h->vk)) {
    log_warn("hotkey {} is taken by another app", spec);
    return false;
  }
  return true;
}

}  // namespace gl
