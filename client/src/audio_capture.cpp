#include "audio_capture.h"
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <wrl/client.h>
#include <map>
#include <vector>
#include "clock.h"
#include "gl/log.h"
#include "win_abi.h"
#include "guard.h"

using Microsoft::WRL::ComPtr;

namespace gl {
namespace {

constexpr int64_t kPadBehind100ns = 1'500'000;  // pad silence up to 150 ms behind now

int64_t to_samples(int64_t t100ns) { return t100ns * kAudioRate / 10'000'000; }

class ActivateHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
 public:
  ActivateHandler() { done = CreateEventW(nullptr, TRUE, FALSE, nullptr); }
  ~ActivateHandler() { CloseHandle(done); }
  HANDLE done;
  STDMETHODIMP QueryInterface(REFIID riid, void** p) override {
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler)) {
      *p = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
    } else if (riid == __uuidof(IAgileObject)) {
      *p = static_cast<IAgileObject*>(this);
    } else {
      *p = nullptr;
      return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
  STDMETHODIMP_(ULONG) Release() override {
    ULONG r = InterlockedDecrement(&ref_);
    if (!r) delete this;
    return r;
  }
  STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override {
    SetEvent(done);
    return S_OK;
  }

 private:
  LONG ref_ = 1;
};

ComPtr<IAudioClient> activate_process(DWORD pid, bool include) {
  abi::AUDIOCLIENT_ACTIVATION_PARAMS ap{};
  ap.ActivationType = abi::AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  ap.ProcessLoopbackParams.TargetProcessId = pid;
  ap.ProcessLoopbackParams.ProcessLoopbackMode =
      include ? abi::PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE : abi::PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
  PROPVARIANT pv{};
  pv.vt = VT_BLOB;
  pv.blob.cbSize = sizeof(ap);
  pv.blob.pBlobData = reinterpret_cast<BYTE*>(&ap);
  auto* h = new ActivateHandler();
  ComPtr<IActivateAudioInterfaceAsyncOperation> op;
  HRESULT hr = ActivateAudioInterfaceAsync(abi::VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, h, &op);
  ComPtr<IAudioClient> client;
  if (SUCCEEDED(hr) && WaitForSingleObject(h->done, 5000) == WAIT_OBJECT_0) {
    HRESULT ar = E_FAIL;
    ComPtr<IUnknown> unk;
    if (SUCCEEDED(op->GetActivateResult(&ar, &unk)) && SUCCEEDED(ar) && unk) unk.As(&client);
    else log_warn("audio: process loopback activation failed 0x{:08X}", (unsigned)ar);
  } else {
    log_warn("audio: ActivateAudioInterfaceAsync 0x{:08X}", (unsigned)hr);
  }
  h->Release();
  return client;
}

ComPtr<IAudioClient> activate_endpoint(EDataFlow flow, const std::wstring& id, std::string* name) {
  ComPtr<IMMDeviceEnumerator> en;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en)))) return {};
  ComPtr<IMMDevice> dev;
  if (!id.empty()) en->GetDevice(id.c_str(), &dev);
  if (!dev && FAILED(en->GetDefaultAudioEndpoint(flow, eConsole, &dev))) return {};
  // Which device this is, for the log: the usual reason a track is silent.
  ComPtr<IPropertyStore> ps;
  if (name && SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &ps))) {
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) *name = narrow(v.pwszVal);
    PropVariantClear(&v);
  }
  DWORD st = 0;
  dev->GetState(&st);
  if (name && st != DEVICE_STATE_ACTIVE) *name += " (not active)";
  ComPtr<IAudioClient> client;
  dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()));
  return client;
}

}  // namespace

bool process_loopback_supported() {
  using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
  auto fn = reinterpret_cast<RtlGetVersionFn>((void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
  OSVERSIONINFOW v{sizeof(v)};
  return fn && fn(&v) == 0 && (v.dwMajorVersion > 10 || (v.dwMajorVersion == 10 && v.dwBuildNumber >= 19041));
}

DWORD find_process_root(const wchar_t* exe) {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;
  std::map<DWORD, DWORD> parent;  // pid -> parent pid, for matching processes
  PROCESSENTRY32W pe{sizeof(pe)};
  for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
    if (_wcsicmp(pe.szExeFile, exe) == 0) parent[pe.th32ProcessID] = pe.th32ParentProcessID;
  CloseHandle(snap);
  for (auto [pid, ppid] : parent)
    if (!parent.count(ppid)) return pid;  // its parent isn't the same app: the root
  return 0;
}

void AudioCapture::start(std::string name, AudioKind kind, AudioTrackEncoder* enc, int64_t t0, PidFn pid,
                         std::wstring device_id) {
  stop();
  name_ = std::move(name);
  kind_ = kind;
  enc_ = enc;
  t0_ = t0;
  pid_ = std::move(pid);
  device_id_ = std::move(device_id);
  stop_ = false;
  wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  th_ = std::thread([this] { guarded("audio capture", [this] { run(); }); });
}

void AudioCapture::stop() {
  if (!th_.joinable()) return;
  stop_ = true;
  SetEvent(wake_);
  th_.join();
  CloseHandle(wake_);
  wake_ = nullptr;
}

void AudioCapture::run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  int64_t next_log = 0;
  while (!stop_) {
    if (!capture_once()) {
      // No device or app yet: keep the track silent and try again shortly.
      if (steady_ms() >= next_log) {
        log_info("audio[{}]: waiting for source", name_);
        next_log = steady_ms() + 60'000;
      }
      for (int i = 0; i < 20 && !stop_; ++i) {
        enc_->pad_to(to_samples(qpc_100ns() - t0_ - kPadBehind100ns));
        WaitForSingleObject(wake_, 100);
      }
    }
  }
  CoUninitialize();
}

bool AudioCapture::capture_once() {
  ComPtr<IAudioClient> client;
  std::string device;
  bool loopback = true;
  switch (kind_) {
    case AudioKind::SystemMix: client = activate_endpoint(eRender, {}, &device); break;
    case AudioKind::Mic: client = activate_endpoint(eCapture, device_id_, &device); loopback = false; break;
    case AudioKind::ProcessOnly:
    case AudioKind::AllButProcess: {
      DWORD pid = pid_ ? pid_() : 0;
      if (!pid && kind_ == AudioKind::ProcessOnly) return false;
      if (!process_loopback_supported()) return false;
      client = activate_process(pid ? pid : GetCurrentProcessId(), kind_ == AudioKind::ProcessOnly);
      break;
    }
  }
  if (!client) return false;

  WAVEFORMATEX wf{};
  wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
  wf.nChannels = kAudioChannels;
  wf.nSamplesPerSec = kAudioRate;
  wf.wBitsPerSample = 32;
  wf.nBlockAlign = wf.nChannels * 4;
  wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
  DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  if (loopback) flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
  HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2'000'000, 0, &wf, nullptr);
  if (FAILED(hr)) { log_warn("audio[{}]: Initialize 0x{:08X}", name_, (unsigned)hr); return false; }
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  client->SetEventHandle(ev);
  ComPtr<IAudioCaptureClient> cap;
  if (FAILED(client->GetService(IID_PPV_ARGS(&cap))) || FAILED(client->Start())) {
    CloseHandle(ev);
    return false;
  }
  log_info("audio[{}]: capturing{}", name_, device.empty() ? "" : " from " + device);
  active_ = true;

  // Also watch the target process for exit, so Discord restarting is picked up.
  HANDLE proc = nullptr;
  if (kind_ == AudioKind::ProcessOnly && pid_) proc = OpenProcess(SYNCHRONIZE, FALSE, pid_());

  bool ok = true;
  std::vector<float> silence;
  while (!stop_ && ok) {
    HANDLE hs[3] = {ev, wake_, proc};
    WaitForMultipleObjects(proc ? 3 : 2, hs, FALSE, 50);
    if (proc && WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) { ok = false; break; }
    for (;;) {
      BYTE* data = nullptr;
      UINT32 frames = 0;
      DWORD fl = 0;
      UINT64 devpos = 0, qpc = 0;
      hr = cap->GetBuffer(&data, &frames, &fl, &devpos, &qpc);
      if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
      if (FAILED(hr)) { ok = false; break; }
      int64_t t = qpc ? (int64_t)qpc : qpc_100ns() - (int64_t)frames * 10'000'000 / kAudioRate;
      const float* f = reinterpret_cast<const float*>(data);
      if (fl & AUDCLNT_BUFFERFLAGS_SILENT) {
        silence.assign((size_t)frames * kAudioChannels, 0.0f);
        f = silence.data();
      }
      if (mono_ && frames > 0 && !(fl & AUDCLNT_BUFFERFLAGS_SILENT)) {
        // A mono mic often arrives as stereo with one side empty. Use the side that has
        // the voice (or both averaged if they're alike) and put it in both ears.
        double el = 0, er = 0;
        for (UINT32 i = 0; i < frames; ++i) { el += f[i * 2] * f[i * 2]; er += f[i * 2 + 1] * f[i * 2 + 1]; }
        const int pick = el > er * 4 ? 0 : er > el * 4 ? 1 : -1;
        mono_buf_.resize((size_t)frames * 2);
        for (UINT32 i = 0; i < frames; ++i) {
          const float v = pick < 0 ? (f[i * 2] + f[i * 2 + 1]) * 0.5f : f[i * 2 + pick];
          mono_buf_[i * 2] = mono_buf_[i * 2 + 1] = v;
        }
        f = mono_buf_.data();
      }
      enc_->write(f, frames, to_samples(t - t0_));
      cap->ReleaseBuffer(frames);
    }
    enc_->pad_to(to_samples(qpc_100ns() - t0_ - kPadBehind100ns));
  }
  if (!ok) log_info("audio[{}]: source lost (0x{:08X}), reopening", name_, (unsigned)hr);
  active_ = false;
  client->Stop();
  if (proc) CloseHandle(proc);
  CloseHandle(ev);
  return ok || stop_;
}

}  // namespace gl
