#pragma once
#include <map>
#include <memory>
#include <string>
#include "film.h"
#include "ui/stage.h"

namespace gl::ui {

// The moving picture behind the first setup: stands still at a stop (a clip that repeats), walks to the
// next (a clip that plays once and hands over to the next stop without a seam).
class FilmStrip {
 public:
  void open(Stage* stage, const fs::path& folder);
  void close();                                   // before the stage goes away
  bool has(const std::string& clip) const;        // is the file there?
  void ready(const std::string& clip, bool loop); // get it ready ahead of time
  void keep_only(const std::vector<std::string>& clips);  // close what isn't needed soon
  void stand(const std::string& clip, double fade_s);
  void walk(const std::string& clip, const std::string& then, double fade_s);
  void finish_walk(double fade_s);                // skip to where it was going
  void set_still(bool on) { still_ = on; }        // no movement: the first picture of each stop, soft changes
  void hold(bool on);                             // freeze (while the PC is being tested, or a game runs)

  // Moves on to `now` (seconds). True when there is something new to draw.
  bool tick(double now);
  void fit();                                     // to the window's size, before drawing on it
  void draw();
  bool walking() const { return walking_; }
  bool waiting() const { return !shown_; }        // nothing to show yet
  bool arrived() const { return top_.shot.bmp || !top_.clip; }  // what was asked for last is on screen, not still the one before
  double walk_time() const { return walking_ && walk_started_ ? at_ : 0; }  // seconds into the walk
  bool walk_moving() const { return walking_ && walk_started_; }
  double walk_length() const;

 private:
  struct Layer {
    std::string name;
    std::shared_ptr<FilmClip> clip;
    double started = -1;                          // when its first picture was shown
    int64_t index = -1;
    Stage::Shot shot;
    double fade_from = -1, fade_s = 0;
  };
  std::shared_ptr<FilmClip> clip(const std::string& name, bool loop);
  void bring(const std::string& name, bool loop, double fade_s);
  bool advance(Layer& l, double now);

  Stage* stage_ = nullptr;
  fs::path folder_;
  std::map<std::string, std::shared_ptr<FilmClip>> open_;
  Layer top_, under_;
  std::string then_;
  bool walking_ = false, walk_started_ = false, still_ = false, held_ = false, shown_ = false, changed_ = false;
  double now_ = 0, at_ = 0, held_at_ = 0;
};

}  // namespace gl::ui
