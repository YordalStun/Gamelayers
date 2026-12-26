#include "clip_sound.h"
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include "ffmpeg.h"
#include "gl/limiter.h"
#include "gl/log.h"
#include "guard.h"
extern "C" {
#include <libswresample/swresample.h>
}

using Microsoft::WRL::ComPtr;

namespace gl {
namespace {
constexpr int64_t kHz = 48000;
std::string u8(const fs::path& p) {
  auto s = p.u8string();
  return std::string(reinterpret_cast<const char*>(s.c_str()), s.size());
}
}  // namespace

// ---------------------------------------------------------------- reading

struct TrackReader::Impl {
  struct Track {
    int stream = -1;
    AVCodecContext* dec = nullptr;
    SwrContext* swr = nullptr;
    std::string title;
    bool wanted = true;
    std::vector<float> pcm;    // from frame `base` on
    int64_t base = 0;
    int64_t end() const { return base + (int64_t)pcm.size() / 2; }
  };
  AVFormatContext* in = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* frm = av_frame_alloc();
  std::vector<Track> t;
  int64_t at = 0;              // the next frame handed out
  int64_t seen = 0;            // the latest moment read from the file, of any track
  bool eof = false;

  ~Impl() {
    for (auto& x : t) { avcodec_free_context(&x.dec); swr_free(&x.swr); }
    av_frame_free(&frm);
    av_packet_free(&pkt);
    avformat_close_input(&in);
  }

  void take(Track& x) {
    while (avcodec_receive_frame(x.dec, frm) >= 0) {
      if (!x.swr) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&x.swr, &stereo, AV_SAMPLE_FMT_FLT, (int)kHz, &frm->ch_layout, (AVSampleFormat)frm->format, frm->sample_rate, 0, nullptr) < 0 ||
            swr_init(x.swr) < 0) {
          swr_free(&x.swr);
          x.wanted = false;
          av_frame_unref(frm);
          return;
        }
      }
      const int room = swr_get_out_samples(x.swr, frm->nb_samples);
      if (room > 0) {
        std::vector<float> got((size_t)room * 2);
        uint8_t* out = reinterpret_cast<uint8_t*>(got.data());
        const int n = swr_convert(x.swr, &out, room, const_cast<const uint8_t**>(frm->extended_data), frm->nb_samples);
        int64_t pos = frm->best_effort_timestamp == AV_NOPTS_VALUE ? x.end() : av_rescale_q(frm->best_effort_timestamp, in->streams[x.stream]->time_base, {1, (int)kHz});
        if (x.pcm.empty()) x.base = std::max(at, pos);
        if (std::llabs(pos - x.end()) <= 96 && !x.pcm.empty()) pos = x.end();  // times in the file are rounded: no tiny holes
        if (n > 0) {
          int64_t from = std::max<int64_t>(0, x.end() - pos);  // already there, or before the moment asked for
          if (pos > x.end()) x.pcm.resize(x.pcm.size() + (size_t)std::min<int64_t>(pos - x.end(), 60 * kHz) * 2, 0.f);
          if (from < n) x.pcm.insert(x.pcm.end(), got.begin() + from * 2, got.begin() + (int64_t)n * 2);
        }
      }
      av_frame_unref(frm);
    }
  }

  void feed() {  // one more packet
    if (av_read_frame(in, pkt) < 0) {
      eof = true;
      for (auto& x : t)
        if (x.wanted && x.dec) { avcodec_send_packet(x.dec, nullptr); take(x); }
      return;
    }
    if (pkt->pts != AV_NOPTS_VALUE) seen = std::max(seen, av_rescale_q(pkt->pts, in->streams[pkt->stream_index]->time_base, {1, (int)kHz}));
    for (auto& x : t)
      if (x.stream == pkt->stream_index && x.wanted && avcodec_send_packet(x.dec, pkt) >= 0) take(x);
    av_packet_unref(pkt);
  }
};

TrackReader::TrackReader() = default;
TrackReader::~TrackReader() = default;

bool TrackReader::open(const fs::path& file, std::string* err) {
  auto fail = [&](std::string m) { if (err) *err = std::move(m); d_.reset(); return false; };
  d_ = std::make_unique<Impl>();
  int r = avformat_open_input(&d_->in, u8(file).c_str(), nullptr, nullptr);
  if (r < 0) return fail("open: " + av_err(r));
  if ((r = avformat_find_stream_info(d_->in, nullptr)) < 0) return fail("info: " + av_err(r));
  for (unsigned i = 0; i < d_->in->nb_streams; ++i) {
    auto* s = d_->in->streams[i];
    if (s->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) { s->discard = AVDISCARD_ALL; continue; }  // no pictures wanted
    Impl::Track x;
    x.stream = (int)i;
    if (const auto* e = av_dict_get(s->metadata, "title", nullptr, 0)) x.title = e->value;
    else if (const auto* h = av_dict_get(s->metadata, "handler_name", nullptr, 0)) x.title = h->value;
    const AVCodec* c = avcodec_find_decoder(s->codecpar->codec_id);
    x.dec = c ? avcodec_alloc_context3(c) : nullptr;
    if (x.dec) x.dec->pkt_timebase = s->time_base;
    if (!x.dec || avcodec_parameters_to_context(x.dec, s->codecpar) < 0 || avcodec_open2(x.dec, c, nullptr) < 0) {
      avcodec_free_context(&x.dec);
      x.wanted = false;
    }
    d_->t.push_back(std::move(x));
  }
  if (d_->t.empty()) return fail("no sound in this video");
  return true;
}

int TrackReader::tracks() const { return d_ ? (int)d_->t.size() : 0; }
std::string TrackReader::title(int i) const { return i >= 0 && i < tracks() ? d_->t[(size_t)i].title : std::string(); }
int64_t TrackReader::at() const { return d_ ? d_->at : 0; }

void TrackReader::only(const std::vector<int>& want) {
  if (!d_) return;
  for (int i = 0; i < tracks(); ++i) {
    auto& x = d_->t[(size_t)i];
    x.wanted = x.dec && std::find(want.begin(), want.end(), i) != want.end();
    d_->in->streams[x.stream]->discard = x.wanted ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
  }
}

bool TrackReader::ended() const {
  return !d_ || (d_->eof && std::all_of(d_->t.begin(), d_->t.end(), [&](auto& x) { return x.end() <= d_->at || x.pcm.empty(); }));
}

void TrackReader::seek(int64_t ms) {
  if (!d_) return;
  ms = std::max<int64_t>(0, ms);
  for (auto& x : d_->t) {
    x.pcm.clear();
    x.base = 0;
    if (x.dec) avcodec_flush_buffers(x.dec);
    swr_free(&x.swr);
  }
  d_->eof = false;
  d_->seen = 0;
  d_->at = ms * kHz / 1000;
  // A little early: AAC needs a frame or two before it sounds right.
  const int64_t to = std::max<int64_t>(0, ms - 120);
  if (av_seek_frame(d_->in, -1, to * 1000, AVSEEK_FLAG_BACKWARD) < 0) av_seek_frame(d_->in, -1, 0, AVSEEK_FLAG_BACKWARD);
}

void TrackReader::read(size_t frames, std::vector<std::vector<float>>& out) {
  out.resize((size_t)tracks());
  for (auto& o : out) o.assign(frames * 2, 0.f);
  if (!d_) return;
  const int64_t to = d_->at + (int64_t)frames;
  // A track that says nothing for two seconds has ended, or hasn't begun: don't read the whole file for it.
  auto enough = [&] {
    for (auto& x : d_->t) if (x.wanted && x.end() < to && d_->seen < to + 2 * kHz) return false;
    return true;
  };
  while (!d_->eof && !enough()) d_->feed();
  for (size_t i = 0; i < d_->t.size(); ++i) {
    auto& x = d_->t[i];
    const int64_t a = std::max(d_->at, x.base), b = std::min(to, x.end());
    if (b > a) std::copy(x.pcm.begin() + (a - x.base) * 2, x.pcm.begin() + (b - x.base) * 2, out[i].begin() + (a - d_->at) * 2);
    const int64_t gone = std::clamp<int64_t>(to - x.base, 0, (int64_t)x.pcm.size() / 2);
    if (gone) {
      x.pcm.erase(x.pcm.begin(), x.pcm.begin() + gone * 2);
      x.base += gone;
    }
  }
  d_->at = to;
}

// ---------------------------------------------------------------- playing

bool SoundPlayer::open_silently(const fs::path& file) {
  close();
  file_ = file;
  stop_ = false;
  reading_done_ = placed_ = false;
  seek_ = 0;
  at_ = 0;
  rate_ = 1;
  master_ = 0;
  reader_ = std::thread([this] { guarded("clip sound, reading", [this] { read_ahead(); }); });
  return true;
}

bool SoundPlayer::open(const fs::path& file) {
  open_silently(file);
  wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  speaker_ = std::thread([this] { guarded("clip sound", [this] { speak(); }); });
  return true;
}

void SoundPlayer::close() {
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  room_.notify_all();
  if (wake_) SetEvent(wake_);
  if (speaker_.joinable()) speaker_.join();
  if (reader_.joinable()) reader_.join();
  if (wake_) CloseHandle(wake_);
  wake_ = nullptr;
  ring_.clear();
  vol_.clear();
  now_.clear();
  mono_.clear();
  peak_.clear();
  playing_ = false;
  file_.clear();
}

void SoundPlayer::volumes(const std::vector<float>& v, const std::vector<bool>& mono) {
  std::lock_guard lk(mu_);
  vol_ = v;
  mono_ = mono;
}

std::vector<float> SoundPlayer::levels() const {
  std::lock_guard lk(mu_);
  return playing_ ? peak_ : std::vector<float>(peak_.size(), 0.f);
}

void SoundPlayer::follow(int64_t video_ms, bool playing) {
  std::lock_guard lk(mu_);
  anchor_ms_ = video_ms;
  anchor_t_ = steady_ms();
  playing_ = playing;
  if (!playing) {
    // Get the sound for this moment ready, so it's there the instant play is pressed.
    const double w = (double)video_ms * kHz / 1000;
    const int64_t a = ring_.empty() ? 0 : ring_.front().at, b = ring_.empty() ? 0 : ring_.back().at + (int64_t)ring_.back().frames;
    if (seek_ < 0 && (ring_.empty() || w < (double)a || (w > (double)b && !reading_done_))) { seek_ = (int64_t)w; room_.notify_all(); }
    if (master_ <= 0) placed_ = false;
  }
}

double SoundPlayer::want(double ahead_ms) const {
  // A window that hangs for a moment (a menu is open) doesn't stop the sound.
  return ((double)anchor_ms_ + (double)std::min<int64_t>(steady_ms() - anchor_t_, 60'000) + ahead_ms) * kHz / 1000;
}

bool SoundPlayer::waiting() const {
  std::lock_guard lk(mu_);
  return seek_ >= 0 || ring_.empty();
}

void SoundPlayer::trim() {
  while (ring_.size() > 1 && (double)(ring_.front().at + (int64_t)ring_.front().frames) < at_ - 4800) ring_.pop_front();
  room_.notify_all();
}

void SoundPlayer::render(float* out, size_t frames, double ahead_ms) {
  std::fill(out, out + frames * 2, 0.f);
  std::lock_guard lk(mu_);
  constexpr float kFade = 1.f / 480, kVol = 1.f / 960;  // 10 ms on and off, 20 ms for a volume
  const bool on = playing_ && seek_ < 0 && !ring_.empty();
  if (!on && master_ <= 0) return;
  const double a = ring_.empty() ? 0 : (double)ring_.front().at, b = ring_.empty() ? 0 : (double)(ring_.back().at + (int64_t)ring_.back().frames);
  bool off = !on;
  if (on) {
    const double w = want(ahead_ms), late = (w - at_) / kHz;  // seconds
    if (!placed_ || std::abs(late) > 0.08) {
      if (master_ > 0 && placed_) off = true;                 // softly down first, then jump
      else if (w >= a && w + (double)frames < b) {
        at_ = w;
        rate_ = 1;
        placed_ = true;
      } else {
        // Not here: read from there. Nearly? Then it comes by itself in a moment.
        if (w < a - kHz / 4 || (w > b + kHz / 2 && !reading_done_)) seek_ = (int64_t)w + kHz / 20;
        else at_ = std::clamp(w, a, b);
        trim();
        return;
      }
    } else {
      rate_ += (1 + std::clamp(late * 0.4, -0.012, 0.012) - rate_) * 0.2;
      if (std::abs(late) < 0.004) rate_ = 1;
    }
  }
  const size_t n = ring_.empty() ? 0 : ring_.front().t.size();
  now_.resize(n, 0.f);
  peak_.resize(n, 0.f);
  for (auto& p : peak_) p *= std::pow(0.05f, (float)frames / kHz / 0.5f);  // gone in half a second
  size_t k = 0;
  for (size_t i = 0; i < frames; ++i) {
    master_ = off ? std::max(0.f, master_ - kFade) : std::min(1.f, master_ + kFade);
    const int64_t f = (int64_t)at_;
    const float part = (float)(at_ - (double)f);
    while (k < ring_.size() && f >= ring_[k].at + (int64_t)ring_[k].frames) ++k;
    if (k < ring_.size() && f >= ring_[k].at) {
      const Block& x = ring_[k];
      const size_t p = (size_t)(f - x.at);
      const Block* y = p + 1 < x.frames ? &x : k + 1 < ring_.size() ? &ring_[k + 1] : nullptr;
      const size_t q = p + 1 < x.frames ? p + 1 : 0;
      float l = 0, r = 0;
      for (size_t t = 0; t < n; ++t) {
        const float to = t < vol_.size() ? vol_[t] : 0.f;
        now_[t] = now_[t] < to ? std::min(to, now_[t] + kVol) : std::max(to, now_[t] - kVol);
        if (now_[t] <= 0) continue;
        const float* s = x.t[t].data() + p * 2;
        const float* e = y ? y->t[t].data() + q * 2 : s;
        float tl = (s[0] + (e[0] - s[0]) * part) * now_[t], tr = (s[1] + (e[1] - s[1]) * part) * now_[t];
        if (t < mono_.size() && mono_[t]) tl = tr = std::abs(tl) < 1e-6f ? tr : std::abs(tr) < 1e-6f ? tl : (tl + tr) / 2;
        peak_[t] = std::max(peak_[t], std::max(std::abs(tl), std::abs(tr)) * master_);
        l += tl;
        r += tr;
      }
      out[i * 2] = l * master_;
      out[i * 2 + 1] = r * master_;
    }
    at_ += rate_;
  }
  if (off && master_ <= 0) placed_ = false;
  for (size_t i = 0; i < frames * 2; ++i)
    if (std::abs(out[i]) > 0.9f) out[i] = std::copysign(0.9f + 0.1f * std::tanh((std::abs(out[i]) - 0.9f) * 10), out[i]);  // soft instead of a crack
  trim();
}

void SoundPlayer::read_ahead() {
  TrackReader rd;
  std::string err;
  if (!rd.open(file_, &err)) {
    log_warn("clip sound: {} has none: {}", narrow(file_.filename().wstring()), err);
    return;
  }
  constexpr size_t kBlock = 2400;       // 50 ms
  constexpr int64_t kAhead = kHz * 3 / 2;
  while (!stop_) {
    int64_t to = -1;
    {
      std::unique_lock lk(mu_);
      room_.wait(lk, [&] {
        return stop_ || seek_ >= 0 || (!reading_done_ && (ring_.empty() || (double)(ring_.back().at + (int64_t)ring_.back().frames) < at_ + kAhead));
      });
      if (stop_) return;
      to = seek_;
    }
    if (to >= 0) rd.seek(to * 1000 / kHz);
    Block b;
    b.at = rd.at();
    b.frames = kBlock;
    rd.read(kBlock, b.t);
    std::lock_guard lk(mu_);
    if (to >= 0) {
      ring_.clear();
      reading_done_ = false;
      if (seek_ == to) seek_ = -1;      // else: already somewhere else again
      at_ = (double)b.at;               // reads ahead from here
      placed_ = false;
    }
    if (rd.ended()) reading_done_ = true;
    ring_.push_back(std::move(b));
  }
}

bool SoundPlayer::stream() {
  ComPtr<IMMDeviceEnumerator> en;
  ComPtr<IMMDevice> dev;
  ComPtr<IAudioClient> client;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
      FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
      FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))))
    return false;
  WAVEFORMATEX f{};
  f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
  f.nChannels = 2;
  f.nSamplesPerSec = (DWORD)kHz;
  f.wBitsPerSample = 32;
  f.nBlockAlign = 8;
  f.nAvgBytesPerSec = f.nSamplesPerSec * 8;
  constexpr DWORD kConvert = 0x80000000 | 0x08000000;  // AUTOCONVERTPCM, SRC_DEFAULT_QUALITY
  HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | kConvert, 400'000, 0, &f, nullptr);
  UINT32 size = 0;
  ComPtr<IAudioRenderClient> out;
  if (SUCCEEDED(hr)) hr = client->SetEventHandle(wake_);
  if (SUCCEEDED(hr)) hr = client->GetBufferSize(&size);
  if (SUCCEEDED(hr)) hr = client->GetService(IID_PPV_ARGS(&out));
  if (SUCCEEDED(hr)) hr = client->Start();
  if (FAILED(hr)) {
    log_warn("clip sound: no speakers to use (0x{:08X})", (unsigned)hr);
    return false;
  }
  REFERENCE_TIME latency = 0;
  client->GetStreamLatency(&latency);
  DWORD task = 0;
  HANDLE pro = AvSetMmThreadCharacteristicsW(L"Audio", &task);
  bool gone = false;
  while (!gone && !stop_) {
    WaitForSingleObject(wake_, 200);
    if (stop_) break;
    UINT32 used = 0;
    if (FAILED(client->GetCurrentPadding(&used))) { gone = true; break; }
    if (const UINT32 room = size - used; room > 0) {
      BYTE* data = nullptr;
      if (FAILED(out->GetBuffer(room, &data))) { gone = true; break; }
      render(reinterpret_cast<float*>(data), room, used * 1000.0 / kHz + (double)latency / 10'000);
      out->ReleaseBuffer(room, 0);
    }
  }
  client->Stop();
  if (pro) AvRevertMmThreadCharacteristics(pro);
  return !gone;
}

void SoundPlayer::speak() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  while (!stop_) {
    guarded("clip sound", [this] { stream(); });
    for (int i = 0; i < 10 && !stop_; ++i) Sleep(100);  // the speakers changed: carry on with the new ones
  }
  CoUninitialize();
}

}  // namespace gl
