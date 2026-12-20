#include "ui/player.h"
#include <mfapi.h>
#include <mfplay.h>
#include <propvarutil.h>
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
  IMFPMediaItem* item = nullptr;
  if (SUCCEEDED(hr) && player_) hr = player_->CreateMediaItemFromURL(file.c_str(), TRUE, 0, &item);
  if (FAILED(hr) || !player_ || !item) {
    log_warn("player: can't open {} (0x{:08x})", narrow(file.wstring()), (unsigned)hr);
    if (item) item->Release();
    close();
    return false;
  }
  // Exactly one audio track on: the one asked for (or the first, if there's no such track).
  DWORD n = 0;
  item->GetNumberOfStreams(&n);
  std::vector<DWORD> audio_streams;
  for (DWORD i = 0; i < n; ++i) {
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(item->GetStreamAttribute(i, MF_MT_MAJOR_TYPE, &v)) && v.vt == VT_CLSID && v.puuid &&
        *v.puuid == MFMediaType_Audio)
      audio_streams.push_back(i);
    PropVariantClear(&v);
  }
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
