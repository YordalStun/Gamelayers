#pragma once
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "gl/look_change.h"

namespace gl {
class FilmClip;
}

namespace gl::ui {

// What's behind the pages: a theme's picture for the place you're at, moving or standing still. One for the whole app.
// It works on a thread of its own and says when there's something new; every page draws the same picture.
class Backdrop {
 public:
  ~Backdrop() { stop(); }
  void start(HWND notify, UINT msg);  // msg: view() has something new
  void stop();

  // A theme's folder, or empty: `flat` everywhere. With light: the change in which the beams swell; without: a soft fade.
  void show(const std::filesystem::path& folder, UINT32 flat, bool with_light);
  void begin_bright();                // as if the setup's light were still on: the first look comes out of it
  void go(int place);                 // into themes::kPlaces
  void refresh();                     // the theme's files changed (more of them are here)
  void shape(int w, int h);           // the window's inside
  void move(bool on);                 // pictures move: the window is in use, and no game is running
  void set_calm(bool on);             // animations off: no beams, no movement
  void lit(bool on);                  // the picture itself is what it's about (picking a theme): less in front of it

  // On the way from one page to another: the theme's own video of it (gl/themes.h, Move). Returns its number, which view() has
  // too: a new way can start while another one is still going on. 0 when it can't be played now.
  // playing() is false again when it's over, was cut short, or didn't work: then the place it went to is there.
  int play(const std::filesystem::path& file, int place);
  void cut_short();
  bool playing() const { return playing_; }
  void stop_at(float at) { stop_at_ = at; }  // for test pictures: it stands still there, 0..1 (less than 0: it goes on)
  bool calm() const { std::lock_guard lk(mu_); return calm_; }

  struct Masks {                      // 0..255: where the page you leave shows, and where the new one does
    int w = 0, h = 0;
    std::vector<uint8_t> leaving, coming;
  };
  struct View {
    std::shared_ptr<const Masks> masks;  // only on the way to another page
    float at = 1, takes = 0;             // 0..1 of that way, and how many seconds it is
    int way = 0;                         // its number
    std::shared_ptr<const look::Picture> sharp, soft;  // soft: the same, tiny and blurred
    uint64_t id = 0;                  // another one for every new picture
    bool cut = false;                 // already in the window's shape
    float lit = 0;                    // 0..1
    bool changing = false;            // on the way to another theme
    float through = 1;                // 0..1 of that way
  };
  View view() const;
  bool changing() const { return changing_; }
  void drawn(double seconds);         // drawing it took this long: a slow PC gets fewer pictures, so there's time for everything else

 private:
  using Clock = std::chrono::steady_clock;
  struct Scene {
    std::filesystem::path folder;
    UINT32 flat = 0;
    int place = 0;
    std::shared_ptr<FilmClip> clip;
    double played = 0;                // seconds of it shown
    int64_t index = -1;
    std::shared_ptr<look::Picture> now;
  };
  void run();
  void open(Scene* s);
  bool advance(Scene* s, double dt);  // true: a new picture
  std::shared_ptr<look::Picture> fit(const look::Picture& p, bool cut);
  void publish(std::shared_ptr<const look::Picture> p, bool cut, float through);
  bool on_the_way(double now);         // true: the next picture of the way, or still waiting for it

  HWND hwnd_ = nullptr;
  UINT msg_ = 0;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::thread th_;
  bool stop_ = false, dirty_ = false;
  // Asked for, under mu_
  std::filesystem::path want_folder_;
  UINT32 want_flat_ = 0x0D0B1C;
  int want_place_ = 0, w_ = 1280, h_ = 760;
  std::filesystem::path want_film_;   // the way to want_place_
  int ways_ = 0;                      // the number of the last one
  bool cut_ = false;
  bool light_ = false, bright_ = false, again_ = false, move_ = false, calm_ = false, want_lit_ = false;
  View view_;
  std::atomic<bool> changing_{false}, playing_{false};
  std::atomic<float> stop_at_{-1};
  mutable std::atomic<bool> told_{false};
  // Only on the thread
  Scene scene_;
  std::shared_ptr<const look::Picture> from_;  // what the change starts at
  bool from_cut_ = false, by_light_ = false, any_ = false;
  std::shared_ptr<FilmClip> film_;    // the way to another page
  int film_way_ = 0;
  double film_began_ = -1, film_asked_ = 0;
  int64_t film_at_ = -1;
  Scene next_;                        // where it ends
  double began_ = -1, takes_ = 0;
  double spent_ = 0, rest_ = 0;       // drawing since the last picture, and the time between two pictures
  float lit_ = 0;
  look::Light la_, lb_;
  look::Change change_;
  int cut_w_ = 960;                   // how large the change is worked out: smaller on a slow PC
  uint64_t count_ = 0;
};
Backdrop& backdrop();

}  // namespace gl::ui
