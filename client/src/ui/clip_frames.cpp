#include "ui/clip_frames.h"
#include <algorithm>
#include <cmath>
#include "../guard.h"
#include "../pictures.h"
#include "gl/log.h"

namespace gl::ui {

std::shared_ptr<const ClipFrames::Pic> ClipFrames::at(const std::filesystem::path& file, int64_t ms) {
  if (file.empty()) return nullptr;
  const Key k{file.wstring(), std::max<int64_t>(0, ms) / 1000};
  std::lock_guard lk(mu_);
  if (auto it = have_.find(k); it != have_.end()) return it->second;
  if (wanted_.empty() || !(wanted_.back() == k)) {
    std::erase(wanted_, k);
    wanted_.push_back(k);
    if (wanted_.size() > 40) wanted_.erase(wanted_.begin());
  }
  if (!worker_.joinable()) worker_ = std::thread([this] { guarded("clip pictures", [this] { run(); return true; }); });
  more_.notify_one();
  return nullptr;
}

void ClipFrames::let_go() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
    wanted_.clear();
  }
  more_.notify_one();
  if (worker_.joinable()) worker_.join();
  worker_ = {};
  stop_ = false;
}

void ClipFrames::run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  static std::atomic<unsigned long long> ids{0};
  std::unique_ptr<Pictures> pics;
  std::wstring open;
  SwsContext* sws = nullptr;
  for (;;) {
    Key k;
    {
      std::unique_lock lk(mu_);
      if (wanted_.empty() && pics && !more_.wait_for(lk, std::chrono::seconds(5), [&] { return stop_ || !wanted_.empty(); })) {
        pics.reset();  // let go of the file: it may be moved or deleted
        open.clear();
      }
      more_.wait(lk, [&] { return stop_ || !wanted_.empty(); });
      if (stop_) break;
      k = wanted_.back();
      wanted_.pop_back();
    }
    std::string why;
    if (open != k.file) {
      pics = open_pictures(k.file, &why, true);
      open = k.file;
      if (!pics) log_info("clip pictures: {}", why);
    }
    std::shared_ptr<Pic> out;
    int64_t at = 0;
    if (pics && pics->seek(k.slot * 1000 + 500))
      if (const Frame f = pics->next(&at)) {
        // The whole picture, in its own shape: what's drawn cuts out the piece it needs.
        auto p = std::make_shared<Pic>();
        p->h = 108;
        p->w = std::clamp((int)std::lround((double)f->width * p->h / std::max(1, f->height)), 32, 400) & ~1;
        p->bgra.assign((size_t)(p->w * p->h * 4), 0);
        sws = sws_getCachedContext(sws, f->width, f->height, (AVPixelFormat)f->format, p->w, p->h, AV_PIX_FMT_BGRA, SWS_AREA, nullptr, nullptr, nullptr);
        uint8_t* dst[4] = {p->bgra.data()};
        int step[4] = {p->w * 4};
        if (sws && sws_scale(sws, f->data, f->linesize, 0, f->height, dst, step) > 0) {
          p->id = ++ids;
          out = std::move(p);
        }
      }
    {
      std::lock_guard lk(mu_);
      if (have_.size() > 600) have_.clear();
      have_[k] = out;
    }
    if (hwnd_ && out) PostMessageW(hwnd_, msg_, 0, 0);
  }
  sws_freeContext(sws);
}

}  // namespace gl::ui
