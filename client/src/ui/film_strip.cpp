#include "ui/film_strip.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include "gl/log.h"

namespace gl::ui {

void FilmStrip::open(Stage* stage, const fs::path& folder) {
  close();
  stage_ = stage;
  folder_ = folder;
}

void FilmStrip::close() {
  top_ = {};
  under_ = {};
  open_.clear();
  walking_ = walk_started_ = shown_ = false;
}

static fs::path file_of(const fs::path& folder, const std::string& clip) { return folder / widen("setup-" + clip + ".mp4"); }

bool FilmStrip::has(const std::string& clip) const {
  std::error_code ec;
  return fs::exists(file_of(folder_, clip), ec);
}

std::shared_ptr<FilmClip> FilmStrip::clip(const std::string& name, bool loop) {
  auto& c = open_[name];
  if (!c && stage_ && has(name)) c = std::make_shared<FilmClip>(stage_->gpu(), file_of(folder_, name), loop && !still_);
  return c;
}

void FilmStrip::ready(const std::string& name, bool loop) { clip(name, loop); }

void FilmStrip::keep_only(const std::vector<std::string>& names) {
  std::erase_if(open_, [&](auto& kv) {
    return kv.first != top_.name && kv.first != under_.name && kv.first != then_ && std::find(names.begin(), names.end(), kv.first) == names.end();
  });
}

void FilmStrip::bring(const std::string& name, bool loop, double fade_s) {
  if (top_.shot.bmp) under_ = std::move(top_);
  top_ = {};
  top_.name = name;
  top_.clip = clip(name, loop);
  top_.fade_s = fade_s;
  open_.erase(name);  // it plays once from the start; next time it's opened again
}

void FilmStrip::stand(const std::string& name, double fade_s) {
  walking_ = walk_started_ = false;
  then_.clear();
  bring(name, true, fade_s);
}

void FilmStrip::walk(const std::string& name, const std::string& then, double fade_s) {
  if (still_ || !has(name)) return stand(then, 0.5);
  ready(then, true);
  then_ = then;
  walking_ = true;
  walk_started_ = false;
  at_ = 0;
  bring(name, false, fade_s);
}

void FilmStrip::finish_walk(double fade_s) {
  if (walking_) stand(std::string(then_), fade_s);
}

double FilmStrip::walk_length() const { return top_.clip ? top_.clip->seconds() : 0; }

void FilmStrip::hold(bool on) {
  if (on == held_) return;
  held_ = on;
  if (on) held_at_ = now_;
  else
    for (Layer* l : {&top_, &under_}) {
      if (l->started >= 0) l->started += now_ - held_at_;
      if (l->fade_from >= 0) l->fade_from += now_ - held_at_;
    }
}

bool FilmStrip::advance(Layer& l, double now) {
  if (!l.clip) return false;
  if (l.started < 0) {
    if (!l.clip->ready()) return false;
    l.started = l.fade_from = now;
  }
  const int64_t due = still_ ? 0 : (int64_t)std::floor((now - l.started) * l.clip->fps() + 0.001);
  if (due == l.index && l.shot.bmp) return false;
  int64_t got = -1;
  auto f = l.clip->at(due, &got);
  if (!f || (got == l.index && l.shot.bmp)) return false;
  l.index = got;
  return stage_->convert(f, &l.shot);
}

bool FilmStrip::tick(double now) {
  now_ = now;
  if (held_) return std::exchange(changed_, false);
  if (walking_ && top_.started >= 0) {
    walk_started_ = true;
    at_ = now - top_.started;
    const double len = top_.clip ? top_.clip->seconds() : 0;
    // The last picture is followed by the first one of the stop, as if it was one film.
    if (top_.clip && at_ >= len && len > 0) {
      auto next = clip(then_, true);
      if (!next || next->ready() || next->failed()) {
        const double from = top_.started + len;
        const std::string name = then_;
        walking_ = walk_started_ = false;
        then_.clear();
        bring(name, true, 0);
        top_.started = top_.fade_from = std::max(from, now - 0.1);
      }
    }
  }
  bool news = advance(top_, now);
  const bool fading = top_.fade_from >= 0 && now - top_.fade_from < top_.fade_s;
  if (under_.shot.bmp) {
    if (top_.shot.bmp && !fading) {  // covered now
      under_ = {};
      news = true;
    } else {
      news |= advance(under_, now);
    }
  }
  shown_ = shown_ || top_.shot.bmp;
  return news || fading || std::exchange(changed_, false);
}

void FilmStrip::fit() {
  for (Layer* l : {&top_, &under_})
    if (l->shot.bmp) stage_->convert(l->shot.from, &l->shot);
}

void FilmStrip::draw() {
  if (under_.shot.bmp) stage_->draw(under_.shot, 1);
  if (!top_.shot.bmp) return;
  float a = 1;
  if (top_.fade_s > 0 && top_.fade_from >= 0) {
    const double k = std::clamp((now_ - top_.fade_from) / top_.fade_s, 0.0, 1.0);
    a = (float)(k * k * (3 - 2 * k));
  }
  stage_->draw(top_.shot, a);
}

}  // namespace gl::ui
