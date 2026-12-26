#include "ui/backdrop.h"
#include <objbase.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include "ffmpeg.h"
#include "film.h"
#include "gl/log.h"
#include "gl/themes.h"
#include "guard.h"

namespace gl::ui {
using look::Picture;
using Microsoft::WRL::ComPtr;
namespace {

constexpr int kW = 1600, kH = 900;  // enough for what lies behind a page, and light on the processor
constexpr double kLight = 1.9, kPlace = 0.6, kSoft = 0.5;

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::shared_ptr<Picture> flat(UINT32 c) {
  auto p = std::make_shared<Picture>();
  p->w = kW, p->h = kH;
  p->px.resize((size_t)kW * kH * 4);
  for (size_t i = 0; i < p->px.size(); i += 4) p->px[i] = (uint8_t)c, p->px[i + 1] = (uint8_t)(c >> 8), p->px[i + 2] = (uint8_t)(c >> 16), p->px[i + 3] = 255;
  return p;
}

// Part of a picture (or all of it) at another size.
bool scale(const uint8_t* const* data, const int* line, int w, int h, int format, Picture* out, bool ten_seventy = true) {
  SwsContext* s = sws_getContext(w, h, (AVPixelFormat)format, out->w, out->h, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
  if (!s) return false;
  if (format != AV_PIX_FMT_BGRA && ten_seventy) {
    const int* k = sws_getCoefficients(SWS_CS_ITU709);
    sws_setColorspaceDetails(s, k, 0, k, 1, 0, 1 << 16, 1 << 16);
  }
  out->px.resize((size_t)out->w * out->h * 4);
  uint8_t* to[4] = {out->px.data()};
  int step[4] = {out->w * 4};
  const bool ok = sws_scale(s, data, line, 0, h, to, step) > 0;
  sws_freeContext(s);
  return ok;
}

std::shared_ptr<Picture> from_file(const std::filesystem::path& file) {
  ComPtr<IWICImagingFactory> wic;
  ComPtr<IWICBitmapDecoder> dec;
  ComPtr<IWICBitmapFrameDecode> fr;
  ComPtr<IWICFormatConverter> conv;
  UINT w = 0, h = 0;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
      FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) || FAILED(dec->GetFrame(0, &fr)) ||
      FAILED(wic->CreateFormatConverter(&conv)) ||
      FAILED(conv->Initialize(fr.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) || FAILED(conv->GetSize(&w, &h)) || !w || !h || w > 8000 || h > 8000)
    return nullptr;
  std::vector<uint8_t> raw((size_t)w * h * 4);
  if (FAILED(conv->CopyPixels(nullptr, w * 4, (UINT)raw.size(), raw.data()))) return nullptr;
  auto p = std::make_shared<Picture>();
  p->w = kW, p->h = kH;
  const uint8_t* d[4] = {raw.data()};
  const int l[4] = {(int)w * 4};
  return scale(d, l, (int)w, (int)h, AV_PIX_FMT_BGRA, p.get()) ? p : nullptr;
}

// Tiny and soft: spread out again it's a blur.
std::shared_ptr<Picture> tiny(const Picture& p) {
  auto t = std::make_shared<Picture>();
  t->w = std::max(8, p.w / 16), t->h = std::max(8, p.h / 16);
  const uint8_t* d[4] = {p.px.data()};
  const int l[4] = {p.w * 4};
  if (!scale(d, l, p.w, p.h, AV_PIX_FMT_BGRA, t.get())) return nullptr;
  return t;
}

}  // namespace

Backdrop& backdrop() {
  static Backdrop b;
  return b;
}

void Backdrop::start(HWND notify, UINT msg) {
  if (th_.joinable()) return;
  hwnd_ = notify;
  msg_ = msg;
  stop_ = false;
  th_ = std::thread([this] {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    guarded("the theme's picture", [this] { run(); });
    scene_ = {};
    CoUninitialize();
  });
}

void Backdrop::stop() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  cv_.notify_all();
  if (th_.joinable()) th_.join();
}

void Backdrop::show(const std::filesystem::path& folder, UINT32 colour, bool with_light) {
  std::lock_guard lk(mu_);
  want_folder_ = folder;
  want_flat_ = colour;
  light_ = with_light;
  dirty_ = true;
  cv_.notify_all();
}
void Backdrop::begin_bright() { std::lock_guard lk(mu_); bright_ = dirty_ = true; cv_.notify_all(); }
void Backdrop::go(int place) { std::lock_guard lk(mu_); if (want_place_ != place) want_place_ = place, dirty_ = true, cv_.notify_all(); }
int Backdrop::play(const std::filesystem::path& file, int place) {
  if (!th_.joinable()) return 0;
  std::lock_guard lk(mu_);
  want_film_ = file;
  want_place_ = place;
  cut_ = false;
  playing_ = dirty_ = true;
  cv_.notify_all();
  return ++ways_;
}
void Backdrop::cut_short() { std::lock_guard lk(mu_); if (playing_) cut_ = dirty_ = true, cv_.notify_all(); }
void Backdrop::refresh() { std::lock_guard lk(mu_); again_ = dirty_ = true; cv_.notify_all(); }
void Backdrop::shape(int w, int h) { std::lock_guard lk(mu_); if (w > 0 && h > 0) w_ = w, h_ = h; }
void Backdrop::move(bool on) { std::lock_guard lk(mu_); if (move_ != on) move_ = on, dirty_ = true, cv_.notify_all(); }
void Backdrop::set_calm(bool on) { std::lock_guard lk(mu_); if (calm_ != on) calm_ = on, dirty_ = true, cv_.notify_all(); }
void Backdrop::lit(bool on) { std::lock_guard lk(mu_); if (want_lit_ != on) want_lit_ = on, dirty_ = true, cv_.notify_all(); }

void Backdrop::drawn(double s) { std::lock_guard lk(mu_); spent_ += s; }

Backdrop::View Backdrop::view() const {
  std::lock_guard lk(mu_);
  told_ = false;
  return view_;
}

void Backdrop::open(Scene* s) {
  s->clip.reset();
  s->played = 0;
  s->index = -1;
  std::error_code ec;
  if (s->folder.empty()) { s->now = flat(s->flat); return; }
  for (const char* name : {themes::kPlaces[s->place], themes::kPlaces[0]}) {
    if (!s->clip && std::filesystem::exists(s->folder / (std::string(name) + ".mp4"), ec)) s->clip = std::make_shared<FilmClip>(nullptr, s->folder / (std::string(name) + ".mp4"), true, 2);
    if (auto p = from_file(s->folder / (std::string(name) + ".jpg"))) { s->now = p; break; }
    if (s->clip) break;
  }
  if (!s->now && s->clip)
    for (int i = 0; i < 100 && !s->clip->ready() && !s->clip->failed(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  if (!s->now) advance(s, 0);
  if (!s->now) s->now = flat(s->flat);
}

bool Backdrop::advance(Scene* s, double dt) {
  if (!s->clip || s->clip->failed()) return false;
  s->played += dt;
  const int64_t due = (int64_t)std::floor(s->played * s->clip->fps() + 0.001);
  if (due == s->index) return false;
  int64_t got = -1;
  const auto f = s->clip->at(due, &got);
  if (!f || got == s->index) return false;
  s->index = got;
  auto p = std::make_shared<Picture>();
  p->w = kW, p->h = kH;
  if (!scale(f->data, f->linesize, f->width, f->height, f->format, p.get())) return false;
  s->now = p;
  return true;
}

// The part of a picture the window shows, as large as the change is worked out.
std::shared_ptr<Picture> Backdrop::fit(const Picture& p, bool cut) {
  int w, h;
  {
    std::lock_guard lk(mu_);
    w = w_, h = h_;
  }
  auto o = std::make_shared<Picture>();
  o->w = std::min(cut_w_, std::max(64, w)) & ~1;
  o->h = std::clamp((int)std::lround((double)o->w * h / w), 32, 2000) & ~1;
  int x = 0, y = 0, pw = p.w, ph = p.h;
  if (!cut) {
    const double a = (double)w / h;
    if (p.w > p.h * a) pw = (int)std::lround(p.h * a), x = (p.w - pw) / 2;
    else ph = (int)std::lround(p.w / a), y = (p.h - ph) / 2;
  }
  const uint8_t* d[4] = {p.px.data() + ((size_t)y * p.w + x) * 4};
  const int l[4] = {p.w * 4};
  scale(d, l, pw, ph, AV_PIX_FMT_BGRA, o.get());
  return o;
}

// The way's video: the picture, and below it the two masks side by side, at half its size.
bool Backdrop::on_the_way(double now) {
  auto over = [&](bool there) {
    film_.reset();
    film_began_ = -1;
    timeEndPeriod(1);
    if (there) {
      scene_ = std::move(next_);
      scene_.played = 0;
      began_ = -1;
    }
    next_ = {};
    {
      std::lock_guard lk(mu_);
      if (want_film_.empty()) playing_ = false;  // or the next one was asked for just now
    }
    if (there) publish(scene_.now, false, 1);
    return !there;
  };
  bool cut;
  {
    std::lock_guard lk(mu_);
    cut = std::exchange(cut_, false);
  }
  if (cut) return over(true), true;
  if (film_->failed() || (film_began_ < 0 && now - film_asked_ > 1.5)) {
    log_warn("the way to the next page can't be played");
    return over(false), false;  // it fades then
  }
  if (film_began_ < 0) {
    if (!film_->ready()) return true;
    film_began_ = now;
    film_at_ = -1;
  }
  const double fps = film_->fps(), takes = film_->seconds();
  if (const float at = stop_at_; at >= 0 && now - film_began_ > at * takes) film_began_ = now - at * takes;
  const int64_t due = (int64_t)((now - film_began_) * fps + 0.001), n = film_->frames();
  if (n > 0 && due >= n) return over(true), true;
  int64_t got = -1;
  const auto f = film_->at(due, &got);
  if (!f || got == film_at_) return true;
  film_at_ = got;
  const int w = f->width, h = f->height * 2 / 3, bits = f->format == AV_PIX_FMT_YUV420P10LE ? 10 : f->format == AV_PIX_FMT_YUV420P ? 8 : 0;
  if (!bits || w < 64 || h < 36) return over(false), false;
  auto p = std::make_shared<Picture>();
  p->w = kW, p->h = kH;
  if (!scale(f->data, f->linesize, w, h, f->format, p.get())) return true;
  auto m = std::make_shared<Masks>();
  m->w = w / 2, m->h = f->height - h;
  for (auto [to, x0] : {std::pair{&m->leaving, 0}, {&m->coming, w / 2}}) {
    to->resize((size_t)m->w * m->h);
    for (int y = 0; y < m->h; ++y) {
      const uint8_t* line = f->data[0] + (size_t)(h + y) * f->linesize[0];
      uint8_t* o = to->data() + (size_t)y * m->w;
      for (int x = 0; x < m->w; ++x) {
        const int v = bits == 10 ? (reinterpret_cast<const uint16_t*>(line)[x0 + x] - 64) * 255 / 876 : (line[x0 + x] - 16) * 255 / 219;
        o[x] = (uint8_t)std::clamp(v, 0, 255);
      }
    }
  }
  auto soft = tiny(*p);
  {
    std::lock_guard lk(mu_);
    view_ = {std::move(m), n > 1 ? (float)got / (float)(n - 1) : 1.f, (float)takes, film_way_, std::move(p), std::move(soft), ++count_, false, lit_, false, 1};
  }
  if (!told_.exchange(true) && hwnd_) PostMessageW(hwnd_, msg_, 0, 0);
  return true;
}

void Backdrop::publish(std::shared_ptr<const Picture> p, bool cut, float through) {
  if (!p) return;
  auto soft = tiny(*p);
  {
    std::lock_guard lk(mu_);
    view_ = {nullptr, 1, 0, 0, std::move(p), std::move(soft), ++count_, cut, lit_, through < 1 && by_light_, through};
  }
  if (!told_.exchange(true) && hwnd_) PostMessageW(hwnd_, msg_, 0, 0);
}

void Backdrop::run() {
  double last = seconds();
  for (;;) {
    std::filesystem::path folder, film;
    UINT32 colour;
    int place;
    bool light, bright, again, move, calm, lit, had;
    double rest;
    int way;
    {
      std::unique_lock lk(mu_);
      if (film_) {  // in step with the screen: one picture each time it shows one
        lk.unlock();
        const double t = seconds();
        DwmFlush();
        if (seconds() - t < 0.002) std::this_thread::sleep_for(std::chrono::milliseconds(3));
        lk.lock();
      }
      const bool busy = film_ || began_ >= 0 || (move_ && !calm_ && scene_.clip) || std::fabs(lit_ - (want_lit_ ? 1.f : 0.f)) > 0.001f;
      if (film_) {}
      else if (busy) cv_.wait_until(lk, Clock::now() + std::chrono::milliseconds(8), [&] { return stop_; });
      else cv_.wait(lk, [&] { return stop_ || dirty_; });
      if (stop_) return;
      rest = std::clamp(std::max(rest_ * 0.8, spent_ * 2), 1 / 31.0, 0.5);
      folder = want_folder_, colour = want_flat_, place = want_place_, film = std::exchange(want_film_, {}), way = ways_;
      had = std::exchange(dirty_, false);
      light = light_, bright = std::exchange(bright_, false), again = std::exchange(again_, false), move = move_ && !calm_, calm = calm_, lit = want_lit_;
    }
    const double now = seconds();
    if (!film.empty()) {
      if (!film_) timeBeginPeriod(1);
      film_ = std::make_shared<FilmClip>(nullptr, film, false, 4);
      film_way_ = way;
      film_asked_ = now;
      film_began_ = -1;
      next_ = {};
      next_.folder = folder, next_.flat = colour, next_.place = place;
      open(&next_);  // ready when the way ends
    }
    if (film_ && (film_->failed() || next_.folder != folder || next_.place != place)) {  // somewhere else all of a sudden
      film_.reset();
      timeEndPeriod(1);
      std::lock_guard lk(mu_);
      if (want_film_.empty()) playing_ = false;
    }
    if (film_) {
      if (on_the_way(now)) { last = now; continue; }
      had = true;
    }
    // 30 pictures a second are enough. Where drawing one takes long, at least half the time is left for the rest.
    if (!had && now - last < rest) continue;
    const double dt = std::min(0.5, now - last);
    last = now;
    {
      std::lock_guard lk(mu_);
      rest_ = rest;
      spent_ = 0;
    }
    bool news = had;

    if (bright) {  // warm light all over, a little deeper towards the bottom
      auto p = flat(0xFFF6DC);
      for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
          uint8_t* q = &p->px[((size_t)y * kW + x) * 4];
          const int k = 256 - y * 40 / kH;
          q[0] = (uint8_t)(q[0] * k >> 8), q[1] = (uint8_t)(q[1] * k >> 8), q[2] = (uint8_t)(q[2] * k >> 8);
        }
      from_ = p, from_cut_ = false;
      any_ = true;
      scene_ = {};
      scene_.now = p;
      scene_.place = -1;
    }
    const bool theme = scene_.folder != folder || (folder.empty() && scene_.flat != colour) || scene_.place < 0;
    if (!any_ || theme || scene_.place != place || again) {
      const bool first = !any_, same = any_ && !theme && scene_.place == place;
      if (!first && !same) {  // from exactly what's on the screen, also when the last change is still going on
        View v;
        {
          std::lock_guard lk(mu_);
          v = view_;
        }
        from_ = (began_ >= 0 || v.masks) && v.sharp ? v.sharp : scene_.now;
        from_cut_ = began_ >= 0 && v.cut;
        by_light_ = theme && light;
        takes_ = by_light_ && !calm ? kLight : theme ? kSoft : calm ? 0.01 : kPlace;
        began_ = now;
        changing_ = by_light_;
      }
      Scene s;
      s.folder = folder, s.flat = colour, s.place = place;
      open(&s);
      if (same && scene_.clip && s.clip) s.played = 0;
      scene_ = std::move(s);
      any_ = news = true;
      if (by_light_ && began_ >= 0) {
        const auto a = fit(*from_, from_cut_), b = fit(*scene_.now, false);
        la_ = look::study(*a), lb_ = look::study(*b);
        change_.set_beams(calm ? 0.f : 1.f);
        began_ = seconds();  // opening took a moment
      }
    }
    if (move && advance(&scene_, dt)) news = true;
    const float to = lit ? 1.f : 0.f;
    if (lit_ != to) {
      const float d = (float)(dt / (calm ? 0.05 : 0.9));
      lit_ = lit_ < to ? std::min(to, lit_ + d) : std::max(to, lit_ - d);
      news = true;
    }

    if (began_ < 0) {
      if (news) publish(scene_.now, false, 1);
      continue;
    }
    const double at = seconds() - began_;
    if (at >= takes_) {
      began_ = -1;
      changing_ = false;
      from_.reset();
      publish(scene_.now, false, 1);
      continue;
    }
    const float p = look::eased(at, takes_);
    auto out = std::make_shared<Picture>();
    if (by_light_) {
      const auto a = fit(*from_, from_cut_), b = fit(*scene_.now, false);
      const double t0 = seconds();
      change_.frame(*a, la_, *b, lb_, p, out.get());
      if (seconds() - t0 > 0.030 && cut_w_ > 480) cut_w_ = cut_w_ * 4 / 5;  // a slow PC gets it a little softer, not slower
      publish(out, true, p);
    } else {
      const auto a = from_cut_ ? fit(*from_, true) : nullptr, b = from_cut_ ? fit(*scene_.now, false) : nullptr;
      const Picture &x = a ? *a : *from_, &y = b ? *b : *scene_.now;
      const int k = (int)std::lround(p * 256);
      out->w = y.w, out->h = y.h;
      out->px.resize(y.px.size());
      if (x.px.size() == y.px.size()) for (size_t i = 0; i < y.px.size(); ++i) out->px[i] = (uint8_t)((x.px[i] * (256 - k) + y.px[i] * k) >> 8);
      else out->px = y.px;
      publish(out, from_cut_, p);
    }
  }
}

}  // namespace gl::ui
