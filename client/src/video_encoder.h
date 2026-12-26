#pragma once
#include <functional>
#include <string>
#include "d3d.h"
#include "ffmpeg.h"

namespace gl {

struct VideoSettings {
  int width = 0, height = 0;   // rounded down to even
  int fps = 60;
  int kbps = 12500;
  std::string codec = "h264";  // h264 | hevc | av1
  std::string encoder = "auto";  // auto | nvenc | software
  std::string quality = "balanced";
};

// Encodes the canvas texture. NVENC reads it straight from the GPU; the
// Media Foundation fallback reads it back to system memory first.
class VideoEncoder {
 public:
  using Sink = std::function<void(AVPacket*)>;
  ~VideoEncoder() { close(); }
  bool open(GpuDevice* gpu, const VideoSettings& s, std::string* err = nullptr);
  void close();

  ID3D11Texture2D* canvas() const { return canvas_.Get(); }
  void clear_canvas();  // black, for gaps before the first frame
  // Encode what's on the canvas now as frame number `pts` (in 1/fps).
  bool encode(int64_t pts, const Sink& sink);
  void flush(const Sink& sink);

  AVCodecContext* ctx() const { return ctx_; }
  const std::string& name() const { return name_; }
  bool hardware_frames() const { return hw_; }
  bool hardware() const { return hw_ || mf_hw_; }  // the graphics card does the encoding
  int width() const { return s_.width; }
  int height() const { return s_.height; }

 private:
  bool try_open(const std::string& codec_name, bool hw_frames, std::string* err);
  void drain(const Sink& sink);

  GpuDevice* gpu_ = nullptr;
  VideoSettings s_;
  ComPtr<ID3D11Texture2D> canvas_;
  ComPtr<ID3D11Texture2D> staging_;
  AVCodecContext* ctx_ = nullptr;
  AVBufferRef* device_ref_ = nullptr;
  AVBufferRef* frames_ref_ = nullptr;
  AVFrame* sw_frame_ = nullptr;
  SwsContext* sws_ = nullptr;
  AVPacket* pkt_ = nullptr;
  std::string name_;
  bool hw_ = false;
  bool mf_hw_ = false;
};

// Encoder names to try for a codec, best first.
std::vector<std::string> encoder_candidates(const std::string& codec, const std::string& pref, unsigned gpu_vendor);

}  // namespace gl
