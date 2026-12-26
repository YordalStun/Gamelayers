#include "ui/splash_film.h"
#include <memory>
#include <vector>
#include "ffmpeg.h"
#include "film.h"
#include "gl/log.h"
extern "C" {
#include <libswscale/swscale.h>
}

namespace gl::ui {
namespace {

struct Player {
  FilmClip clip;
  std::vector<uint8_t> pixels;
  int64_t shown = -1;
  SwsContext* sws = nullptr;
  explicit Player(const fs::path& file) : clip(nullptr, file, false, 2) {}  // so small that the processor is quickest
  ~Player() { sws_freeContext(sws); }

  const void* at(float t) {
    int64_t which = -1;
    const auto f = clip.at((int64_t)(t * clip.fps()), &which);
    if (f && which != shown) {
      sws = sws_getCachedContext(sws, f->width, f->height, (AVPixelFormat)f->format, kFilmW, kFilmH, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
      if (sws) {
        const int* k = sws_getCoefficients(SWS_CS_ITU709);
        sws_setColorspaceDetails(sws, k, 0, k, 1, 0, 1 << 16, 1 << 16);
        std::vector<uint8_t> next((size_t)kFilmW * kFilmH * 4);
        uint8_t* to[4] = {next.data()};
        const int step[4] = {kFilmW * 4};
        if (sws_scale(sws, f->data, f->linesize, 0, f->height, to, step) > 0) {
          for (size_t i = 3; i < next.size(); i += 4) next[i] = 255;
          pixels = std::move(next);
          shown = which;
        }
      }
    }
    return pixels.empty() ? nullptr : pixels.data();
  }
};

}  // namespace

SplashFilm splash_film(const fs::path& file) {
  std::error_code ec;
  if (!fs::exists(file, ec)) return {};
  auto p = std::make_shared<Player>(file);
  for (int i = 0; i < 40 && !p->clip.ready() && !p->clip.failed(); ++i) Sleep(5);
  if (!p->clip.ready()) {
    log_warn("splash: its film wasn't ready in time, so it's drawn");
    return {};
  }
  return [p](float t) { return p->at(t); };
}

}  // namespace gl::ui
