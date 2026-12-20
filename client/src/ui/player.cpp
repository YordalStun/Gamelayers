#include "ui/player.h"
#include <mfapi.h>
#include <mfplay.h>
#include <propvarutil.h>
#include <algorithm>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cmath>
#include <string>
#include <vector>
#include "gl/log.h"
#include "gl/util.h"

namespace gl::ui {

namespace {
LRESULT CALLBACK video_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    auto* p = reinterpret_cast<VideoPlayer*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (p && p->is_open()) p->repaint();
    else FillRect(dc, &ps.rcPaint, (HBRUSH)GetStockObject(BLACK_BRUSH));
    EndPaint(h, &ps);
    return 0;
  }
  if (m == WM_ERASEBKGND) return 1;
  if (m == WM_LBUTTONUP) {  // click the picture: play / pause
    if (auto* p = reinterpret_cast<VideoPlayer*>(GetWindowLongPtrW(h, GWLP_USERDATA))) p->toggle();
    InvalidateRect(GetParent(h), nullptr, FALSE);
    return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

int64_t to_ms(const PROPVARIANT& v) { return v.vt == VT_I8 ? v.hVal.QuadPart / 10'000 : 0; }
}  // namespace

IMFMediaSource* open_media_source(const std::wstring& file) {
  IMFSourceResolver* res = nullptr;
  if (FAILED(MFCreateSourceResolver(&res)) || !res) return nullptr;
  MF_OBJECT_TYPE type = MF_OBJECT_INVALID;
  IUnknown* unk = nullptr;
  HRESULT hr = res->CreateObjectFromURL(file.c_str(), MF_RESOLUTION_MEDIASOURCE, nullptr, &type, &unk);
  res->Release();
  IMFMediaSource* src = nullptr;
  if (SUCCEEDED(hr) && unk) unk->QueryInterface(IID_PPV_ARGS(&src));
  if (unk) unk->Release();
  return src;
}

std::vector<unsigned long> audio_stream_order(IMFMediaSource* src) {
  std::vector<std::pair<DWORD, DWORD>> found;  // (track id, stream index)
  IMFPresentationDescriptor* pd = nullptr;
  if (!src || FAILED(src->CreatePresentationDescriptor(&pd)) || !pd) return {};
  DWORD n = 0;
  pd->GetStreamDescriptorCount(&n);
  for (DWORD i = 0; i < n; ++i) {
    BOOL sel = FALSE;
    IMFStreamDescriptor* sd = nullptr;
    if (FAILED(pd->GetStreamDescriptorByIndex(i, &sel, &sd)) || !sd) continue;
    IMFMediaTypeHandler* th = nullptr;
    GUID major{};
    DWORD id = 0;
    if (SUCCEEDED(sd->GetMediaTypeHandler(&th)) && th && SUCCEEDED(th->GetMajorType(&major)) && major == MFMediaType_Audio &&
        SUCCEEDED(sd->GetStreamIdentifier(&id)))
      found.push_back({id, i});
    if (th) th->Release();
    sd->Release();
  }
  pd->Release();
  std::sort(found.begin(), found.end());
  std::vector<unsigned long> out;
  for (auto& f : found) out.push_back(f.second);
  return out;
}

bool media_foundation_ready() {
  static bool started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
  return started;
}

// What Windows plays for audio track `k` (counted the player's way): loudness
// and pitch of the first second. False if Media Foundation can't read it.
bool windows_hears(const fs::path& file, int k, double* rms, double* hz, std::string* order) {
  IMFMediaSource* src = open_media_source(file.wstring());
  if (!src) {
    if (order) *order = "(Windows can't open MP4 files here)";
    return false;
  }
  auto streams = audio_stream_order(src);
  if (order) {
    *order = "";
    for (auto s : streams) *order += (order->empty() ? "" : ",") + std::to_string(s);
  }
  IMFSourceReader* rd = nullptr;
  bool ok = k < (int)streams.size() && SUCCEEDED(MFCreateSourceReaderFromMediaSource(src, nullptr, &rd)) && rd;
  if (ok) {
    const DWORD si = streams[k];
    rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd->SetStreamSelection(si, TRUE);
    IMFMediaType* mt = nullptr;
    MFCreateMediaType(&mt);
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    ok = SUCCEEDED(rd->SetCurrentMediaType(si, nullptr, mt));
    mt->Release();
    UINT32 ch = 2, rate = 48000;
    if (ok) {
      IMFMediaType* cur = nullptr;
      if (SUCCEEDED(rd->GetCurrentMediaType(si, &cur)) && cur) {
        cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
        cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        cur->Release();
      }
    }
    std::vector<float> left;
    while (ok && left.size() < rate) {
      DWORD idx = 0, flags = 0;
      LONGLONG ts = 0;
      IMFSample* smp = nullptr;
      if (FAILED(rd->ReadSample(si, 0, &idx, &flags, &ts, &smp)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
      if (!smp) continue;
      IMFMediaBuffer* buf = nullptr;
      if (SUCCEEDED(smp->ConvertToContiguousBuffer(&buf)) && buf) {
        BYTE* p = nullptr;
        DWORD len = 0;
        if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
          const auto* f = reinterpret_cast<const float*>(p);
          for (DWORD i = 0; i + ch <= len / 4; i += ch) left.push_back(f[i]);
          buf->Unlock();
        }
        buf->Release();
      }
      smp->Release();
    }
    // Skip the encoder's start-up, then measure.
    const size_t from = std::min<size_t>(left.size(), rate / 10);
    double sum = 0;
    int crossings = 0;
    for (size_t i = from; i < left.size(); ++i) {
      sum += left[i] * left[i];
      if (i > from && (left[i - 1] < 0) != (left[i] < 0)) ++crossings;
    }
    const double secs = (double)(left.size() - from) / rate;
    *rms = left.size() > from ? std::sqrt(sum / (left.size() - from)) : 0;
    *hz = secs > 0 ? crossings / 2.0 / secs : 0;
    ok = left.size() > from;
  }
  if (rd) rd->Release();
  src->Shutdown();
  src->Release();
  return ok;
}


bool VideoPlayer::open(HWND parent, const std::filesystem::path& file, int audio) {
  close();
  static bool started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
  if (!started) return false;
  static bool reg = [] {
    WNDCLASSW wc{};
    wc.lpfnWndProc = video_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"GameLayersVideo";
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    return RegisterClassW(&wc) != 0;
  }();
  (void)reg;
  video_ = CreateWindowExW(0, L"GameLayersVideo", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
  SetWindowLongPtrW(video_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  HRESULT hr = MFPCreateMediaPlayer(nullptr, FALSE, 0, nullptr, video_, &player_);
  // Our own media source, so its streams can be matched to the file's tracks.
  IMFMediaSource* src = SUCCEEDED(hr) ? open_media_source(file.wstring()) : nullptr;
  IMFPMediaItem* item = nullptr;
  if (src && player_) hr = player_->CreateMediaItemFromObject(src, TRUE, 0, &item);
  else if (SUCCEEDED(hr)) hr = E_FAIL;
  if (FAILED(hr) || !player_ || !item) {
    log_warn("player: can't open {} (0x{:08x})", narrow(file.wstring()), (unsigned)hr);
    if (item) item->Release();
    if (src) src->Release();
    close();
    return false;
  }
  // Exactly one audio track on: the one asked for (or the first, if there's no such track),
  // found by its place in the file, not by Windows' numbering.
  std::vector<unsigned long> audio_streams = audio_stream_order(src);
  src->Release();  // the media item holds its own reference
  audio_ = audio >= 0 && audio < (int)audio_streams.size() ? audio : 0;
  for (size_t k = 0; k < audio_streams.size(); ++k) item->SetStreamSelection(audio_streams[k], (int)k == audio_);
  hr = player_->SetMediaItem(item);
  item->Release();
  if (FAILED(hr)) {
    log_warn("player: can't play {} (0x{:08x})", narrow(file.wstring()), (unsigned)hr);
    close();
    return false;
  }
  log_info("player: {} audio tracks, playing track {}", audio_streams.size(), audio_ + 1);
  file_ = file;
  return true;
}

void VideoPlayer::close() {
  if (player_) {
    player_->Shutdown();
    player_->Release();
    player_ = nullptr;
  }
  if (video_) DestroyWindow(video_);
  video_ = nullptr;
  file_.clear();
  pending_seek_ = -1;
  want_play_ = false;
}

void VideoPlayer::place(RECT r) {
  if (!video_) return;
  if (r.right <= r.left || r.bottom <= r.top) { ShowWindow(video_, SW_HIDE); return; }
  SetWindowPos(video_, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  if (player_) player_->UpdateVideo();
}

void VideoPlayer::play() {
  want_play_ = true;
  was_playing_ = false;
  if (player_) player_->Play();
}

void VideoPlayer::pause() {
  want_play_ = false;
  if (player_) player_->Pause();
}

void VideoPlayer::toggle() { playing() ? pause() : play(); }

bool VideoPlayer::playing() const {
  if (!player_) return false;
  MFP_MEDIAPLAYER_STATE st = MFP_MEDIAPLAYER_STATE_EMPTY;
  player_->GetState(&st);
  return st == MFP_MEDIAPLAYER_STATE_PLAYING || (want_play_ && st == MFP_MEDIAPLAYER_STATE_EMPTY);
}

void VideoPlayer::seek(int64_t ms) {
  if (!player_) return;
  PROPVARIANT v;
  PropVariantInit(&v);
  v.vt = VT_I8;
  v.hVal.QuadPart = std::max<int64_t>(0, ms) * 10'000;
  if (FAILED(player_->SetPosition(MFP_POSITIONTYPE_100NS, &v))) pending_seek_ = ms;  // not ready yet
  else pending_seek_ = -1;
}

int64_t VideoPlayer::position_ms() const {
  if (!player_) return 0;
  if (pending_seek_ >= 0) return pending_seek_;
  PROPVARIANT v;
  PropVariantInit(&v);
  if (FAILED(player_->GetPosition(MFP_POSITIONTYPE_100NS, &v))) return 0;
  int64_t ms = to_ms(v);
  PropVariantClear(&v);
  return ms;
}

int64_t VideoPlayer::duration_ms() const {
  if (!player_) return 0;
  PROPVARIANT v;
  PropVariantInit(&v);
  if (FAILED(player_->GetDuration(MFP_POSITIONTYPE_100NS, &v))) return 0;
  int64_t ms = to_ms(v);
  PropVariantClear(&v);
  return ms;
}

void VideoPlayer::tick() {
  if (!player_) return;
  if (pending_seek_ >= 0) seek(pending_seek_);
  if (want_play_) {
    MFP_MEDIAPLAYER_STATE st = MFP_MEDIAPLAYER_STATE_EMPTY;
    player_->GetState(&st);
    // Stopped after playing = reached the end: stay stopped. Stopped before
    // it ever played = the file just finished opening: start now.
    if (st == MFP_MEDIAPLAYER_STATE_STOPPED) {
      if (was_playing_) want_play_ = false;
      else player_->Play();
    }
    was_playing_ = st == MFP_MEDIAPLAYER_STATE_PLAYING || (was_playing_ && st != MFP_MEDIAPLAYER_STATE_STOPPED);
  }
}

void VideoPlayer::repaint() {
  if (player_) player_->UpdateVideo();
}

}  // namespace gl::ui
