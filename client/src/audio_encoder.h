#pragma once
#include <functional>
#include <mutex>
#include <vector>
#include "ffmpeg.h"

namespace gl {

constexpr int kAudioRate = 48000;
constexpr int kAudioChannels = 2;

// One AAC track. Takes 48 kHz stereo float, keeps the timeline gap-free:
// late or missing audio becomes silence so every track stays in sync with video.
class AudioTrackEncoder {
 public:
  using Sink = std::function<void(AVPacket*)>;  // pts in 1/48000, from recording start
  ~AudioTrackEncoder() { close(); }
  bool open(int kbps, Sink sink);
  void close();

  // Samples whose first frame was captured at `pos` (samples since recording start).
  void write(const float* interleaved, int64_t frames, int64_t pos);
  // Pad with silence up to `pos` if nothing arrived (silent loopback sends nothing).
  void pad_to(int64_t pos);
  void flush();

  AVCodecContext* ctx() const { return ctx_; }
  int64_t written() const { return written_; }

 private:
  void push(const float* interleaved, int64_t frames);  // nullptr = silence
  void encode_ready(bool final);

  std::mutex mu_;
  AVCodecContext* ctx_ = nullptr;
  AVFrame* frame_ = nullptr;
  AVPacket* pkt_ = nullptr;
  Sink sink_;
  std::vector<float> fifo_;  // interleaved
  int64_t written_ = 0;      // samples accepted onto the timeline
  int64_t encoded_ = 0;      // samples sent to the encoder
};

}  // namespace gl
