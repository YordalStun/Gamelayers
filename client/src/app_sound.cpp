#include "app_sound.h"
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include "film.h"
#include "gl/log.h"
#include "guard.h"

using Microsoft::WRL::ComPtr;

namespace gl {
namespace {
constexpr double kRate = 48000;
constexpr float kMasterStep = 1.f / (0.18f * 48000);  // 0.18 s from full to silent

// Cuts the little silences AAC leaves at both ends, and fades the last second over into the first.
void melt(std::vector<float>& p) {
  constexpr size_t kEnd = 4800, kOver = 48000;
  size_t n = p.size() / 2;
  if (n < 2 * kEnd + 3 * kOver) return;
  p.erase(p.begin(), p.begin() + kEnd * 2);
  n -= 2 * kEnd;
  p.resize(n * 2);
  for (size_t i = 0; i < kOver; ++i) {
    const float a = (float)i / kOver * 1.5707963f, in = std::sin(a), out = std::cos(a);
    for (int c = 0; c < 2; ++c) p[i * 2 + c] = p[i * 2 + c] * in + p[(n - kOver + i) * 2 + c] * out;
  }
  p.resize((n - kOver) * 2);
}
}  // namespace

void AppSound::start() {
  if (th_.joinable()) return;
  stop_ = false;
  wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  th_ = std::thread([this] { guarded("app sound", [this] { run(); }); });
}

void AppSound::stop() {
  if (!th_.joinable()) return;
  {
    std::lock_guard lk(mu_);
    stop_ = true;
  }
  SetEvent(wake_);
  th_.join();
  CloseHandle(wake_);
  wake_ = nullptr;
  std::lock_guard lk(mu_);
  voices_.clear();
  later_.clear();
  sounds_.clear();
  files_.clear();
  waiting_.clear();
}

void AppSound::add(const std::string& name, const fs::path& file, bool seamless) {
  {
    std::lock_guard lk(mu_);
    if (files_.count(name)) return;
    files_[name] = file;
    waiting_.push_back({name, file, seamless});
  }
  if (wake_) SetEvent(wake_);
}

bool AppSound::has(const std::string& name) const {
  std::lock_guard lk(mu_);
  auto it = sounds_.find(name);
  return it != sounds_.end() && it->second;
}

void AppSound::play(const std::string& name, float gain, double from_s) {
  std::lock_guard lk(mu_);
  auto it = sounds_.find(name);
  if (it == sounds_.end()) {
    if (files_.count(name)) later_.push_back({name, gain, false, 0, from_s, false, steady_ms()});
    return;
  }
  if (!it->second) return;
  // The same tap many times in a row must not pile up.
  int same = 0;
  for (auto& v : voices_) same += v.name == name;
  if (same >= 4) return;
  Voice v;
  v.name = name;
  v.pcm = it->second;
  v.at = (size_t)std::max(0.0, from_s * kRate);
  v.gain = v.target = gain;
  voices_.push_back(std::move(v));
}

void AppSound::loop(const std::string& name, float gain, double fade_s, bool anywhere) {
  std::lock_guard lk(mu_);
  const float frames = (float)std::max(1.0, fade_s * kRate);
  for (auto& v : voices_)
    if (v.loop && v.name == name) {
      v.target = gain;
      v.step = std::abs(gain - v.gain) / frames;
      v.end_when_silent = false;
      return;
    }
  auto it = sounds_.find(name);
  if (it == sounds_.end()) {
    std::erase_if(later_, [&](auto& l) { return l.loop && l.name == name; });
    if (files_.count(name)) later_.push_back({name, gain, true, fade_s, 0, anywhere, steady_ms()});
    return;
  }
  if (!it->second) return;
  Voice v;
  v.name = name;
  v.pcm = it->second;
  v.loop = true;
  if (anywhere) v.at = (size_t)(steady_ms() * 48) % std::max<size_t>(1, v.pcm->size() / 2);
  v.target = gain;
  v.step = gain / frames;
  voices_.push_back(std::move(v));
}

void AppSound::fade_out(const std::string& name, double fade_s) {
  std::lock_guard lk(mu_);
  std::erase_if(later_, [&](auto& l) { return l.name == name; });
  for (auto& v : voices_)
    if (v.name == name) {
      v.target = 0;
      v.step = std::max(v.gain, 0.001f) / (float)std::max(1.0, fade_s * kRate);
      v.end_when_silent = true;
    }
}

void AppSound::set_audible(bool on) {
  std::lock_guard lk(mu_);
  audible_ = on;
  master_to_ = on ? volume_ : 0.f;
}

void AppSound::set_volume(float v) {
  std::lock_guard lk(mu_);
  volume_ = std::clamp(v, 0.f, 4.f);
  if (audible_) master_to_ = volume_;
}

bool AppSound::wanted() const {
  std::lock_guard lk(mu_);
  return !stop_ && master_to_ > 0;
}

void AppSound::remove(const std::string& name) {
  std::lock_guard lk(mu_);
  sounds_.erase(name);
  files_.erase(name);
  std::erase_if(waiting_, [&](auto& w) { return w.name == name; });
  std::erase_if(later_, [&](auto& l) { return l.name == name; });
}

void AppSound::load_waiting() {
  for (;;) {
    Waiting next;
    {
      std::lock_guard lk(mu_);
      if (waiting_.empty() || stop_) return;
      next = waiting_.front();
      waiting_.erase(waiting_.begin());
    }
    auto pcm = std::make_shared<std::vector<float>>();
    const bool ok = decode_sound(next.file, pcm.get()) && pcm->size() >= 2;
    if (ok && next.seamless) melt(*pcm);
    std::vector<Later> now;
    {
      std::lock_guard lk(mu_);
      if (!files_.count(next.name)) continue;  // nobody wants it any more
      sounds_[next.name] = ok ? Pcm(pcm) : nullptr;
      for (auto& l : later_)
        if (l.name == next.name) now.push_back(l);
      std::erase_if(later_, [&](auto& l) { return l.name == next.name; });
    }
    // A single sound that comes late begins where it would be by now, or is left out when it belongs to something that has passed.
    for (auto& l : now)
      if (l.loop) loop(l.name, l.gain, l.fade_s, l.anywhere);
      else if (steady_ms() - l.asked < 400) play(l.name, l.gain, l.from_s + (double)std::max<int64_t>(0, steady_ms() - l.asked - 60) / 1000);
  }
}

void AppSound::mix(float* out, size_t frames) {
  std::fill(out, out + frames * 2, 0.f);
  std::lock_guard lk(mu_);
  const bool silent = master_ <= 0 && master_to_ <= 0;
  for (auto& v : voices_) {
    const auto& p = *v.pcm;
    const size_t n = p.size() / 2;
    for (size_t i = 0; i < frames; ++i) {
      if (v.at >= n) {
        if (!v.loop) break;
        v.at = 0;
      }
      if (v.gain != v.target) v.gain = v.gain < v.target ? std::min(v.target, v.gain + v.step) : std::max(v.target, v.gain - v.step);
      if (!silent) {
        out[i * 2] += p[v.at * 2] * v.gain;
        out[i * 2 + 1] += p[v.at * 2 + 1] * v.gain;
      }
      ++v.at;
    }
  }
  std::erase_if(voices_, [](const Voice& v) { return (!v.loop && v.at * 2 >= v.pcm->size()) || (v.end_when_silent && v.gain <= 0); });
  for (size_t i = 0; i < frames; ++i) {
    if (master_ != master_to_) master_ = master_ < master_to_ ? std::min(master_to_, master_ + kMasterStep) : std::max(master_to_, master_ - kMasterStep);
    for (int c = 0; c < 2; ++c) {
      float& x = out[i * 2 + c];
      x *= master_;
      if (std::abs(x) > 0.9f) x = std::copysign(0.9f + 0.1f * std::tanh((std::abs(x) - 0.9f) * 10), x);  // soft instead of a crack
    }
  }
}

bool AppSound::stream() {
  ComPtr<IMMDeviceEnumerator> en;
  ComPtr<IMMDevice> dev;
  ComPtr<IAudioClient> client;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) ||
      FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
      FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))))
    return false;  // no speakers: silent, and that's fine
  WAVEFORMATEX f{};
  f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
  f.nChannels = 2;
  f.nSamplesPerSec = (DWORD)kRate;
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
    log_warn("app sound: no speakers to use (0x{:08X})", (unsigned)hr);
    return false;
  }
  DWORD task = 0;
  HANDLE pro = AvSetMmThreadCharacteristicsW(L"Audio", &task);
  bool gone = false;
  int64_t heard = steady_ms();
  while (!gone) {
    WaitForSingleObject(wake_, 200);
    {
      std::lock_guard lk(mu_);
      if (stop_) break;
      if (master_ > 0 || master_to_ > 0) heard = steady_ms();
    }
    if (steady_ms() - heard > 5000) break;  // let the speakers go: an open one keeps a PC from going to sleep
    UINT32 used = 0;
    if (FAILED(client->GetCurrentPadding(&used))) { gone = true; break; }
    if (const UINT32 room = size - used; room > 0) {
      BYTE* data = nullptr;
      if (FAILED(out->GetBuffer(room, &data))) { gone = true; break; }
      mix(reinterpret_cast<float*>(data), room);
      out->ReleaseBuffer(room, 0);
    }
  }
  client->Stop();
  if (pro) AvRevertMmThreadCharacteristics(pro);
  return !gone;
}

void AppSound::run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  // Files are read on another thread, so a long one never makes the sound stutter.
  std::thread reader([this] {
    guarded("reading sounds", [this] {
      for (;;) {
        load_waiting();
        {
          std::lock_guard lk(mu_);
          if (stop_) return;
        }
        Sleep(30);
      }
    });
  });
  for (;;) {
    bool fine = false;
    if (wanted()) guarded("app sound", [&] { fine = stream(); });
    bool end = false;
    for (int i = 0; i < (fine || !wanted() ? 1 : 33) && !end; ++i) {  // the speakers changed: carry on with the new ones in 2 s
      {
        std::lock_guard lk(mu_);
        end = stop_;
      }
      if (!end) Sleep(wanted() && fine ? 0 : 60);
    }
    if (end) break;
  }
  reader.join();
  CoUninitialize();
}

}  // namespace gl
