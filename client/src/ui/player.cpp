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
#include <map>
#include <mutex>
#include "gl/audio_match.h"
#include "gl/log.h"
#include "muxer.h"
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
  if (m == WM_SETCURSOR) {
    if (auto* p = reinterpret_cast<VideoPlayer*>(GetWindowLongPtrW(h, GWLP_USERDATA)); p && p->no_cursor && p->no_cursor()) {
      SetCursor(nullptr);
      return TRUE;
    }
  }
  if (m == WM_LBUTTONUP) {  // click the picture: play / pause
    if (auto* p = reinterpret_cast<VideoPlayer*>(GetWindowLongPtrW(h, GWLP_USERDATA))) {
      if (p->on_click) { const auto f = p->on_click; f(); }  // it may give this window another player
      else p->toggle();
    }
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

namespace {
// Loudness every 50 ms of the given Media Foundation streams, as Windows decodes them.
std::vector<Envelope> mf_envelopes(IMFMediaSource* src, const std::vector<unsigned long>& streams, int64_t max_ms) {
  std::vector<Envelope> out(streams.size());
  IMFSourceReader* rd = nullptr;
  if (FAILED(MFCreateSourceReaderFromMediaSource(src, nullptr, &rd)) || !rd) return {};
  rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
  std::vector<UINT32> chans(streams.size(), 2), rates(streams.size(), 48000);
  std::map<DWORD, size_t> slot;
  for (size_t k = 0; k < streams.size(); ++k) {
    const DWORD si = streams[k];
    rd->SetStreamSelection(si, TRUE);
    IMFMediaType* mt = nullptr;
    MFCreateMediaType(&mt);
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    mt->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    const bool ok = SUCCEEDED(rd->SetCurrentMediaType(si, nullptr, mt));
    mt->Release();
    if (!ok) { rd->Release(); return {}; }
    IMFMediaType* cur = nullptr;
    if (SUCCEEDED(rd->GetCurrentMediaType(si, &cur)) && cur) {
      cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &chans[k]);
      cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rates[k]);
      cur->Release();
    }
    slot[si] = k;
  }
  std::vector<double> acc(streams.size(), 0);
  std::vector<int64_t> cnt(streams.size(), 0);
  std::vector<bool> done(streams.size(), false);
  size_t left = streams.size();
  int guard = 0;
  while (left > 0 && ++guard < 200000) {
    DWORD idx = 0, flags = 0;
    LONGLONG ts = 0;
    IMFSample* smp = nullptr;
    if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &idx, &flags, &ts, &smp))) break;
    auto it = slot.find(idx);
    if (it == slot.end()) { if (smp) smp->Release(); if (flags & MF_SOURCE_READERF_ERROR) break; continue; }
    const size_t k = it->second;
    if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) || ts / 10'000 > max_ms) {
      if (!done[k]) { done[k] = true; --left; rd->SetStreamSelection(idx, FALSE); }
      if (smp) smp->Release();
      continue;
    }
    if (!smp) continue;
    IMFMediaBuffer* buf = nullptr;
    if (SUCCEEDED(smp->ConvertToContiguousBuffer(&buf)) && buf) {
      BYTE* p = nullptr;
      DWORD len = 0;
      if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
        const auto* f = reinterpret_cast<const float*>(p);
        const UINT32 ch = std::max<UINT32>(1, chans[k]);
        const int64_t per = std::max<int64_t>(1, rates[k] / 20);
        for (DWORD i = 0; i + ch <= len / 4; i += ch) {
          double v = 0;
          for (UINT32 c = 0; c < ch; ++c) v += f[i + c];
          v /= ch;
          acc[k] += v * v;
          if (++cnt[k] == per) {
            const double rms = std::sqrt(acc[k] / (double)per);
            out[k].push_back((float)std::clamp(rms > 1e-9 ? 20 * std::log10(rms) : -80.0, -80.0, 0.0));
            acc[k] = 0;
            cnt[k] = 0;
          }
        }
        buf->Unlock();
      }
      buf->Release();
    }
    smp->Release();
  }
  rd->Release();
  return out;
}

std::string join(const std::vector<unsigned long>& v) {
  std::string s;
  for (auto x : v) s += (s.empty() ? "" : ",") + std::to_string(x);
  return s;
}
}  // namespace

std::vector<unsigned long> audio_streams_by_sound(const fs::path& file) {
  static std::mutex mu;
  static std::map<std::string, std::vector<unsigned long>> cache;
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  const auto mtime = fs::last_write_time(file, ec).time_since_epoch().count();
  const std::string key = narrow(file.wstring()) + "|" + std::to_string(size) + "|" + std::to_string(mtime);
  {
    std::lock_guard lk(mu);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
  }
  if (!media_foundation_ready()) return {};
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // harmless if this thread already has COM
  IMFMediaSource* src = open_media_source(file.wstring());
  if (!src) return {};
  const auto sorted = audio_stream_order(src);
  std::vector<unsigned long> out = sorted;
  if (sorted.size() > 1) {
    constexpr int64_t kListen = 90'000;  // the first minute and a half is plenty to tell tracks apart
    const auto mine = audio_envelopes(file, kListen, 50);
    const auto theirs = mf_envelopes(src, sorted, kListen);
    if (mine.size() == sorted.size() && theirs.size() == sorted.size()) {
      const auto m = match_tracks(mine, theirs);
      bool full = true;
      for (size_t k = 0; k < m.size(); ++k) {
        if (m[k] < 0) { full = false; break; }
        out[k] = sorted[(size_t)m[k]];
      }
      if (!full) out = sorted;
      log_info("player: {} audio tracks; Windows streams by id {}, matched by sound {}", sorted.size(), join(sorted), join(out));
    } else {
      log_warn("player: couldn't compare tracks by sound ({} in file, {} from Windows)", mine.size(), theirs.size());
    }
  }
  src->Shutdown();
  src->Release();
  std::lock_guard lk(mu);
  cache[key] = out;
  return out;
}

// What Windows plays for audio track `k` (counted the player's way): loudness
// and pitch of the first second. False if Media Foundation can't read it.
bool windows_hears(const fs::path& file, int k, double* rms, double* hz, std::string* order) {
  IMFMediaSource* src = open_media_source(file.wstring());
  if (!src) {
    if (order) *order = "(Windows can't open MP4 files here)";
    return false;
  }
  auto streams = audio_streams_by_sound(file);
  if (streams.empty()) streams = audio_stream_order(src);
  if (order) *order = join(audio_stream_order(src)) + " -> " + join(streams);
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

// The player does everything later, and says so here (on this thread).
struct VideoPlayer::Events final : IMFPMediaPlayerCallback {
  ULONG refs = 1;
  int arrived = 0;  // how many times it got where it was sent
  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    if (id != __uuidof(IUnknown) && id != __uuidof(IMFPMediaPlayerCallback)) { *out = nullptr; return E_NOINTERFACE; }
    *out = static_cast<IMFPMediaPlayerCallback*>(this);
    AddRef();
    return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG n = --refs;
    if (!n) delete this;
    return n;
  }
  STDMETHODIMP_(void) OnMediaPlayerEvent(MFP_EVENT_HEADER* e) override {
    if (e && e->eEventType == MFP_EVENT_TYPE_POSITION_SET) ++arrived;
  }
};

bool VideoPlayer::open(HWND parent, const std::filesystem::path& file, int audio) {
  close();
  static bool started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
  if (!started) return false;
  static bool reg = [] {
    WNDCLASSW wc{};
    wc.lpfnWndProc = video_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"LobbyTapesVideo";
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    return RegisterClassW(&wc) != 0;
  }();
  (void)reg;
  video_ = CreateWindowExW(0, L"LobbyTapesVideo", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
  SetWindowLongPtrW(video_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  events_ = new Events;
  HRESULT hr = MFPCreateMediaPlayer(nullptr, FALSE, 0, events_, video_, &player_);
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
  std::vector<unsigned long> audio_streams = audio_streams_by_sound(file);
  if (audio_streams.size() != audio_stream_order(src).size()) audio_streams = audio_stream_order(src);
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
  rate_ = 1;
  if (muted_) player_->SetMute(TRUE);
  return true;
}

void VideoPlayer::mute(bool on) {
  muted_ = on;
  if (player_) player_->SetMute(on);
}

bool VideoPlayer::rate(float r) {
  if (!player_) return false;
  if (r == rate_) return true;
  if (FAILED(player_->SetRate(r))) return false;
  rate_ = r;
  return true;
}

void VideoPlayer::swap(VideoPlayer& o) {
  std::swap(player_, o.player_);
  std::swap(video_, o.video_);
  std::swap(placed_, o.placed_);
  std::swap(file_, o.file_);
  std::swap(pending_seek_, o.pending_seek_);
  std::swap(sent_to_, o.sent_to_);
  std::swap(sent_at_, o.sent_at_);
  std::swap(want_play_, o.want_play_);
  std::swap(want_show_, o.want_show_);
  std::swap(events_, o.events_);
  std::swap(asked_, o.asked_);
  std::swap(was_playing_, o.was_playing_);
  std::swap(audio_, o.audio_);
  std::swap(rate_, o.rate_);
  std::swap(piece_, o.piece_);
  for (auto* p : {this, &o}) {
    if (p->video_) SetWindowLongPtrW(p->video_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(p));
    p->mute(p->muted_);
  }
}

void VideoPlayer::piece(D2D1_RECT_F r) {
  auto same = [](float a, float b) { return std::fabs(a - b) < 0.0005f; };
  if (same(r.left, piece_.left) && same(r.top, piece_.top) && same(r.right, piece_.right) && same(r.bottom, piece_.bottom)) return;
  const MFVideoNormalizedRect n{r.left, r.top, r.right, r.bottom};
  if (player_ && SUCCEEDED(player_->SetVideoSourceRect(&n))) {  // it can't before the first picture: then next time
    piece_ = r;
    if (!playing()) player_->UpdateVideo();
  }
}

void VideoPlayer::close() {
  piece_ = {0, 0, 1, 1};
  if (player_) {
    player_->Shutdown();
    player_->Release();
    player_ = nullptr;
  }
  if (events_) events_->Release();
  events_ = nullptr;
  asked_ = 0;
  sent_at_ = 0;
  if (video_) DestroyWindow(video_);
  video_ = nullptr;
  placed_ = {};
  file_.clear();
  pending_seek_ = -1;
  sent_to_ = -1;
  want_play_ = false;
  want_show_ = false;
}

void VideoPlayer::place(RECT r) {
  if (!video_) return;
  if (r.right <= r.left || r.bottom <= r.top) r = {};
  // The page says this each time it's drawn. Doing it again every time makes videos next to each other flash: each one
  // was lifted over the others, and drew itself once more in the middle of its next picture.
  if (EqualRect(&r, &placed_)) return;
  const bool there = !IsRectEmpty(&placed_);
  placed_ = r;
  if (IsRectEmpty(&r)) { ShowWindow(video_, SW_HIDE); return; }
  SetWindowPos(video_, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_SHOWWINDOW | SWP_NOACTIVATE | (there ? SWP_NOZORDER : 0));
  if (player_) player_->UpdateVideo();
}

void VideoPlayer::play() {
  want_play_ = true;
  was_playing_ = false;
  sent_at_ = GetTickCount64();  // if it's still on its way somewhere: starting takes a moment too
  if (player_) player_->Play();
}

void VideoPlayer::pause() {
  want_play_ = false;
  if (player_) player_->Pause();
}

void VideoPlayer::toggle() { want_play_ ? pause() : play(); }

// Empty while the file is still opening (seconds, on a slow PC).
static MFP_MEDIAPLAYER_STATE state_of(IMFPMediaPlayer* p) {
  MFP_MEDIAPLAYER_STATE st = MFP_MEDIAPLAYER_STATE_EMPTY;
  if (p) p->GetState(&st);
  return st;
}

bool VideoPlayer::playing() const {
  if (!player_ || !want_play_) return false;  // paused counts at once; Windows needs a moment for it
  const auto st = state_of(player_);
  return st == MFP_MEDIAPLAYER_STATE_PLAYING || st == MFP_MEDIAPLAYER_STATE_EMPTY;
}

void VideoPlayer::seek(int64_t ms) {
  if (!player_) return;
  PROPVARIANT v;
  PropVariantInit(&v);
  v.vt = VT_I8;
  v.hVal.QuadPart = std::max<int64_t>(0, ms) * 10'000;
  // While it's opening Windows says yes, and then forgets it: see tick().
  if (state_of(player_) == MFP_MEDIAPLAYER_STATE_EMPTY || FAILED(player_->SetPosition(MFP_POSITIONTYPE_100NS, &v))) pending_seek_ = ms;
  else { pending_seek_ = -1; ++asked_; }
  sent_to_ = std::max<int64_t>(0, ms);
  sent_at_ = GetTickCount64();
}

void VideoPlayer::show(int64_t ms) {
  seek(ms);
  want_show_ = player_ != nullptr;  // see tick()
}

bool VideoPlayer::seeking() const {
  if (!player_) return false;
  if (pending_seek_ >= 0 || state_of(player_) == MFP_MEDIAPLAYER_STATE_EMPTY) return true;
  if (sent_to_ < 0) return false;
  return GetTickCount64() - sent_at_ < 1500 && (events_->arrived < asked_ || std::llabs(true_position_ms() - sent_to_) > 400);
}

int64_t VideoPlayer::position_ms() const {
  if (!player_) return 0;
  // Until it's there, the player still says where it was before.
  return seeking() ? std::max<int64_t>(0, sent_to_) : true_position_ms();
}

int64_t VideoPlayer::true_position_ms() const {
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
  // It got there: from now on it's where the player says. (Just before it starts, that's zero for a moment.)
  if (sent_to_ >= 0 && pending_seek_ < 0 && !seeking() && state_of(player_) != MFP_MEDIAPLAYER_STATE_STOPPED) {
    sent_to_ = -1;
    asked_ = events_->arrived;
  }
  // Paused, Windows draws the picture of the new place by itself. Before it has ever played it doesn't: then it
  // has to be asked for one picture, and only once it's there, or it's the old one.
  if (want_play_) want_show_ = false;
  if (want_show_ && pending_seek_ < 0 && (events_->arrived >= asked_ || GetTickCount64() - sent_at_ > 300)) {
    const auto st = state_of(player_);
    if (st == MFP_MEDIAPLAYER_STATE_STOPPED) player_->FrameStep();
    else if (st == MFP_MEDIAPLAYER_STATE_PAUSED) player_->UpdateVideo();
    if (st == MFP_MEDIAPLAYER_STATE_STOPPED || st == MFP_MEDIAPLAYER_STATE_PAUSED) want_show_ = false;
  }
  if (want_play_) {
    const auto st = state_of(player_);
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
