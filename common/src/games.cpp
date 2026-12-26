#include "gl/games.h"
#include <algorithm>
#include <cctype>
#include "gl/util.h"

namespace gl::games {

bool is_never_a_game(std::string_view exe_in) {
  const std::string exe = to_lower(std::string(exe_in));
  static const char* never[] = {
      // Windows itself
      "explorer.exe", "applicationframehost.exe", "searchhost.exe", "startmenuexperiencehost.exe", "shellexperiencehost.exe",
      "lockapp.exe", "logonui.exe", "dwm.exe", "taskmgr.exe", "mmc.exe", "systemsettings.exe", "textinputhost.exe",
      "screenclippinghost.exe", "snippingtool.exe", "magnify.exe", "rundll32.exe", "consent.exe",
      // browsers
      "chrome.exe", "msedge.exe", "firefox.exe", "opera.exe", "opera_gx.exe", "brave.exe", "vivaldi.exe", "iexplore.exe",
      "arc.exe", "msedgewebview2.exe",
      // video and streaming
      "vlc.exe", "mpc-hc64.exe", "mpc-hc.exe", "mpc-be64.exe", "mpv.exe", "potplayermini64.exe", "wmplayer.exe",
      "video.ui.exe", "microsoft.media.player.exe", "netflix.exe", "obs64.exe", "obs32.exe", "streamlabs obs.exe",
      "spotify.exe",
      // assistants and notes
      "claude.exe", "chatgpt.exe", "copilot.exe", "cursor.exe", "notion.exe", "obsidian.exe", "figma.exe",
      // chat, launchers, overlays
      "discord.exe", "discordptb.exe", "discordcanary.exe", "teams.exe", "ms-teams.exe", "slack.exe", "zoom.exe", "telegram.exe", "whatsapp.exe", "signal.exe",
      "steam.exe", "steamwebhelper.exe", "epicgameslauncher.exe", "eadesktop.exe", "origin.exe", "battle.net.exe",
      "upc.exe", "ubisoftconnect.exe", "galaxyclient.exe", "riotclientservices.exe", "riotclientux.exe",
      "leagueclientux.exe", "leagueclient.exe", "xboxpcapp.exe", "gamebar.exe", "nvidia overlay.exe", "nvcontainer.exe",
      "amdrsserv.exe", "radeonsoftware.exe", "lobbytapes.exe", "gamelayers.exe",
      // work apps that present full-screen
      "powerpnt.exe", "winword.exe", "excel.exe", "outlook.exe", "onenote.exe", "acrord32.exe", "acrobat.exe",
      "code.exe", "devenv.exe", "windowsterminal.exe", "cmd.exe", "powershell.exe", "pwsh.exe", "notepad.exe",
      "mstsc.exe", "msrdc.exe", "vmware.exe", "virtualboxvm.exe", "photos.exe", "microsoft.photos.exe",
      // creative apps that use the GPU
      "blender.exe", "unity.exe", "unrealeditor.exe", "photoshop.exe", "afterfx.exe", "premiere pro.exe",
      "resolve.exe", "davinci resolve.exe", "blender-launcher.exe",
      // Wallpaper Engine, SteamVR
      "wallpaper32.exe", "wallpaper64.exe", "ui32.exe", "vrmonitor.exe", "vrcompositor.exe", "vrdashboard.exe"};
  for (auto* n : never)
    if (exe == n) return true;
  return false;
}

bool is_app_window(std::string_view window_class, bool maximised, bool title_bar) {
  return window_class.starts_with("Chrome_WidgetWin_") || (maximised && title_bar);
}

static std::string tidy(std::string s) {
  s = trim(s);
  // Common noise in version info and exe names.
  static const char* tails[] = {" (64-bit)", " (32-bit)", " 64-bit", " x64", " (x64)", "-Win64-Shipping", "-Win64-Test",
                                "-WinGDK-Shipping", "_Win64_Shipping", " Game", ".exe", " Launcher"};
  for (bool again = true; again;) {
    again = false;
    for (auto* t : tails) {
      const std::string tl = to_lower(t);
      if (s.size() > tl.size() && to_lower(s.substr(s.size() - tl.size())) == tl) {
        s.erase(s.size() - tl.size());
        s = trim(s);
        again = true;
      }
    }
  }
  return s;
}

static bool usable(const std::string& s) {
  if (s.size() < 2) return false;
  const std::string l = to_lower(s);
  // Engine boilerplate rather than a game's name.
  static const char* generic[] = {"bootstrapper", "bootstrappackagedgame", "unrealgame", "ue4game", "game", "unity", "launcher", "client",
                                  "application", "main", "win64", "shipping", "unity player", "unreal engine"};
  for (auto* g : generic)
    if (l == g) return false;
  return true;
}

std::string display_name(std::string_view description, std::string_view product, std::string_view title,
                         std::string_view exe) {
  for (std::string_view c : {description, product, title}) {
    std::string t = tidy(std::string(c));
    if (usable(t) && t.size() <= 60) return t;
  }
  std::string stem(exe);
  if (auto dot = stem.rfind('.'); dot != std::string::npos) stem.erase(dot);
  stem = tidy(stem);
  return stem.empty() ? std::string("Game") : stem;
}

std::string manifest_name(std::string_view acf, std::string_view folder) {
  // "installdir"		"Counter-Strike Global Offensive"
  auto value = [&](std::string_view key) {
    std::string out;
    auto at = to_lower(std::string(acf)).find("\"" + std::string(key) + "\"");
    if (at == std::string::npos) return out;
    at = acf.find('"', at + key.size() + 2);
    if (at == std::string_view::npos) return out;
    for (++at; at < acf.size() && acf[at] != '"'; ++at) {
      if (acf[at] == '\\' && at + 1 < acf.size()) ++at;
      out += acf[at];
    }
    return out;
  };
  if (to_lower(value("installdir")) != to_lower(std::string(folder))) return {};
  std::string name = value("name");
  for (std::string_view mark : {"\u2122", "\u00AE", "\u00A9"})
    for (size_t at; (at = name.find(mark)) != std::string::npos;) name.erase(at, mark.size());
  return trim(name);
}

std::string steam_name(const std::filesystem::path& exe_path) {
  namespace fs = std::filesystem;
  auto low = [](const fs::path& p) { auto s = p.filename().u8string(); return to_lower(std::string(s.begin(), s.end())); };
  // <library>/steamapps/common/<folder>/.../game.exe
  for (fs::path dir = exe_path.parent_path(); dir.has_parent_path() && dir != dir.parent_path(); dir = dir.parent_path()) {
    const fs::path common = dir.parent_path(), apps = common.parent_path();
    if (low(common) != "common" || low(apps) != "steamapps") continue;
    const auto folder = dir.filename().u8string();
    std::error_code ec;
    for (fs::directory_iterator it(apps, ec), end; !ec && it != end; it.increment(ec)) {
      if (!low(it->path()).starts_with("appmanifest_")) continue;
      if (auto text = read_file(it->path()))
        if (auto n = manifest_name(*text, std::string(folder.begin(), folder.end())); !n.empty()) return n;
    }
    return {};
  }
  return {};
}

std::string slug(std::string_view name) {
  std::string out;
  for (unsigned char c : name)
    if (std::isalnum(c)) out += (char)std::tolower(c);
  if (out.empty()) out = "game";
  if (out.size() > 32) out.resize(32);
  return out;
}

}  // namespace gl::games
