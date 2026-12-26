#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include "app_sound.h"
#include "gl/themes.h"

namespace gl::ui {

// What the app sounds like: every page of a theme has its own quiet loop, every way between two pages its own sound, and
// a button gives a soft tap. One for the whole app, used from the window's thread. When it may be heard is the window's
// business (LibraryWindow::sound_rest): only while you use it, never during a game or a video.
class Ambience {
 public:
  void start(const std::filesystem::path& media);  // the folder with the tap
  void stop();
  void wear(const std::filesystem::path& folder, const std::vector<themes::Sound>& sounds, double fade);  // a theme's; empty: none
  void go(int place, double fade);                 // into themes::kPlaces; -1: nowhere, and everything is let go of
  void way(const std::filesystem::path& file);     // on the way to another page
  void cut_short();
  void audible(bool on);
  void set(bool on, int volume);                   // the settings; volume 0..100
  void tap();                                      // a button
  void tick();                                     // the mouse comes onto one
  static float gain_of(int volume);
  AppSound& player() { return player_; }           // for the tests

 private:
  void change(const std::string& to, const std::filesystem::path& file, double fade);
  AppSound player_;
  bool started_ = false, on_ = true, heard_ = false;
  std::filesystem::path folder_;
  std::vector<themes::Sound> sounds_;
  int place_ = -1;
  std::string now_, before_, way_;                 // names in the player: the files
  ULONGLONG ticked_ = 0;
};
Ambience& ambience();

}  // namespace gl::ui
