#include "audio_encoder.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "gl/log.h"

namespace gl {

bool AudioTrackEncoder::open(int kbps, Sink sink) {
  close();
  sink_ = std::move(sink);
  const AVCodec* c = avcodec_find_encoder(AV_CODEC_ID_AAC);
  if (!c) return false;
  ctx_ = avcodec_alloc_context3(c);
  ctx_->sample_rate = kAudioRate;
  ctx_->sample_fmt = AV_SAMPLE_FMT_FLTP;
  av_channel_layout_default(&ctx_->ch_layout, kAudioChannels);
  ctx_->bit_rate = (int64_t)kbps * 1000;
  ctx_->time_base = {1, kAudioRate};
  ctx_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  int r = avcodec_open2(ctx_, c, nullptr);
  if (r < 0) { log_error("audio: aac open {}", av_err(r)); avcodec_free_context(&ctx_); return false; }
  frame_ = av_frame_alloc();
  frame_->nb_samples = ctx_->frame_size;  // 1024
  frame_->format = ctx_->sample_fmt;
  av_channel_layout_copy(&frame_->ch_layout, &ctx_->ch_layout);
  frame_->sample_rate = kAudioRate;
  av_frame_get_buffer(frame_, 0);
  pkt_ = av_packet_alloc();
  written_ = encoded_ = 0;
  power_ = 0;
  fifo_.clear();
  return true;
}

void AudioTrackEncoder::close() {
  std::lock_guard lk(mu_);
  if (ctx_) avcodec_free_context(&ctx_);
  av_frame_free(&frame_);
  av_packet_free(&pkt_);
}

void AudioTrackEncoder::push(const float* d, int64_t frames) {
  size_t old = fifo_.size();
  fifo_.resize(old + (size_t)frames * kAudioChannels, 0.0f);
  if (d) std::memcpy(fifo_.data() + old, d, (size_t)frames * kAudioChannels * sizeof(float));
  written_ += frames;
  if (d) for (int64_t i = 0; i < frames * kAudioChannels; ++i) power_ += (double)d[i] * d[i];
  if (tap_) tap_(d, frames);
  encode_ready(false);
}

double AudioTrackEncoder::level_db() {
  std::lock_guard lk(mu_);
  const double rms = written_ ? std::sqrt(power_ / (double)(written_ * kAudioChannels)) : 0;
  return rms > 1e-6 ? 20 * std::log10(rms) : -120.0;
}

void AudioTrackEncoder::write(const float* d, int64_t frames, int64_t pos) {
  std::lock_guard lk(mu_);
  if (!ctx_ || frames <= 0) return;
  constexpr int64_t kSlack = kAudioRate / 50;  // 20 ms of jitter is fine
  if (pos > written_ + kSlack) {
    push(nullptr, pos - written_);  // gap -> silence
  } else if (pos < written_ - kSlack) {
    int64_t skip = written_ - pos;  // overlaps audio we already padded
    if (skip >= frames) return;
    d += skip * kAudioChannels;
    frames -= skip;
  }
  push(d, frames);
}

void AudioTrackEncoder::pad_to(int64_t pos) {
  std::lock_guard lk(mu_);
  if (ctx_ && pos > written_) push(nullptr, pos - written_);
}

void AudioTrackEncoder::encode_ready(bool final) {
  const int n = ctx_->frame_size;
  size_t avail = fifo_.size() / kAudioChannels;
  size_t off = 0;
  while (avail - off >= (size_t)n || (final && avail > off)) {
    int take = (int)std::min<size_t>(n, avail - off);
    av_frame_make_writable(frame_);
    auto* L = reinterpret_cast<float*>(frame_->data[0]);
    auto* R = reinterpret_cast<float*>(frame_->data[1]);
    const float* src = fifo_.data() + off * kAudioChannels;
    for (int i = 0; i < n; ++i) {
      L[i] = i < take ? src[i * 2] : 0.0f;
      R[i] = i < take ? src[i * 2 + 1] : 0.0f;
    }
    frame_->pts = encoded_;
    encoded_ += n;
    off += take;
    if (avcodec_send_frame(ctx_, frame_) == 0) {
      while (avcodec_receive_packet(ctx_, pkt_) == 0) {
        sink_(pkt_);
        av_packet_unref(pkt_);
      }
    }
  }
  fifo_.erase(fifo_.begin(), fifo_.begin() + (ptrdiff_t)(off * kAudioChannels));
}

void AudioTrackEncoder::flush() {
  std::lock_guard lk(mu_);
  if (!ctx_) return;
  encode_ready(true);
  avcodec_send_frame(ctx_, nullptr);
  while (avcodec_receive_packet(ctx_, pkt_) == 0) {
    sink_(pkt_);
    av_packet_unref(pkt_);
  }
}

}  // namespace gl
