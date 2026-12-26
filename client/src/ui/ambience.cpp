#include "ui/ambience.h"
#include <algorithm>
#include <utility>

namespace gl::ui {

Ambience& ambience() {
  static Ambience a;
  return a;
}

float Ambience::gain_of(int volume) {  // 70 is how loud it was made; the ear hears steps like these as even
  const float v = (float)std::clamp(volume, 0, 100) / 70.f;
  return v * v;
}

void Ambience::start(const std::filesystem::path& media) {
  if (started_) return;
  started_ = true;
  player_.start();
  player_.add("tap", media / "setup-tap.m4a");
  player_.add("tick", media / "setup-tick.m4a");
}

void Ambience::stop() {
  if (!started_) return;
  started_ = false;
  player_.stop();
  now_.clear(), before_.clear(), way_.clear();
}

void Ambience::change(const std::string& to, const std::filesystem::path& file, double fade) {
  if (to == now_) return;
  if (!now_.empty()) player_.fade_out(now_, fade);
  if (!before_.empty() && before_ != to) player_.remove(before_);  // two at a time are enough
  before_ = std::exchange(now_, to);
  if (to.empty()) return;
  player_.add(to, file, true);
  player_.loop(to, 1.f, fade, true);
}

void Ambience::go(int place, double fade) {
  place_ = place;
  if (!started_) return;
  if (place < 0) {
    change({}, {}, fade);
    if (!before_.empty()) player_.remove(std::exchange(before_, {}));
    return;
  }
  for (const std::string& p : {std::string(themes::kPlaces[(size_t)place]), std::string(themes::kPlaces[0])})
    for (auto& s : sounds_)
      if (s.place == p) {
        const auto file = folder_ / s.file.name;
        return change(narrow(file.wstring()) + "/" + s.file.sha256, file, fade);
      }
  change({}, {}, fade);
}

void Ambience::wear(const std::filesystem::path& folder, const std::vector<themes::Sound>& sounds, double fade) {
  folder_ = folder;
  sounds_ = sounds;
  if (place_ >= 0) go(place_, fade);
}

void Ambience::way(const std::filesystem::path& file) {
  cut_short();
  if (!started_ || !on_) return;
  // Read now, and it starts a moment later: it has to be heard with the picture, so it's never kept waiting for long.
  way_ = "way:" + narrow(file.wstring());
  player_.add(way_, file);
  player_.play(way_);
}

void Ambience::cut_short() {
  if (way_.empty()) return;
  player_.fade_out(way_, 0.15);
  player_.remove(std::exchange(way_, {}));
}

void Ambience::audible(bool on) {
  heard_ = on;
  if (started_) player_.set_audible(heard_ && on_);
}

void Ambience::set(bool on, int volume) {
  on_ = on;
  player_.set_volume(gain_of(volume));
  audible(heard_);
}

void Ambience::tap() { if (started_) player_.play("tap"); }

void Ambience::tick() {
  if (!started_ || GetTickCount64() - ticked_ < 70) return;  // a mouse that sweeps over a list
  ticked_ = GetTickCount64();
  player_.play("tick");
}

}  // namespace gl::ui
