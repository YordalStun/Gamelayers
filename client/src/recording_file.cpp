#include "recording_file.h"
#include <algorithm>
#include "gl/log.h"

namespace gl {

bool RecordingFile::open(const std::filesystem::path& p, std::string* err) {
  close();
  h_ = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h_ == INVALID_HANDLE_VALUE) {
    if (err) *err = "can't create the recording (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  pos_ = size_ = 0;
  held_ = -1;
  failed_ = false;
  front_.clear();
  constexpr int kBuffer = 256 * 1024;
  io_ = avio_alloc_context(static_cast<unsigned char*>(av_malloc(kBuffer)), kBuffer, 1, this, nullptr, &write_cb, &seek_cb);
  return io_ != nullptr;
}

bool RecordingFile::put(int64_t at, const uint8_t* d, size_t n) {
  while (n > 0) {
    OVERLAPPED o{};
    o.Offset = (DWORD)(at & 0xFFFFFFFF);
    o.OffsetHigh = (DWORD)(at >> 32);
    DWORD done = 0;
    if (!WriteFile(h_, d, (DWORD)std::min<size_t>(n, 1 << 30), &done, &o) || done == 0) return false;
    at += done;
    d += done;
    n -= done;
  }
  return true;
}

int RecordingFile::write_cb(void* self, const uint8_t* d, int n) {
  auto& f = *static_cast<RecordingFile*>(self);
  if (f.failed_) return AVERROR(EIO);
  int64_t at = f.pos_;
  size_t left = (size_t)n;
  if (f.held_ >= 0 && at < f.held_) {
    const size_t part = (size_t)std::min<int64_t>((int64_t)left, f.held_ - at);
    f.front_.push_back({at, {d, d + part}});
    at += (int64_t)part;
    d += part;
    left -= part;
  }
  if (left && !f.put(at, d, left)) {
    f.failed_ = true;
    return GetLastError() == ERROR_DISK_FULL ? AVERROR(ENOSPC) : AVERROR(EIO);
  }
  f.pos_ += n;
  f.size_ = std::max(f.size_, f.pos_);
  return n;
}

int64_t RecordingFile::seek_cb(void* self, int64_t to, int whence) {
  auto& f = *static_cast<RecordingFile*>(self);
  switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE: return f.size_;
    case SEEK_SET: f.pos_ = to; break;
    case SEEK_CUR: f.pos_ += to; break;
    case SEEK_END: f.pos_ = f.size_ + to; break;
    default: return AVERROR(EINVAL);
  }
  return f.pos_;
}

void RecordingFile::hold_front() {
  avio_flush(io_);
  held_ = size_;
}

bool RecordingFile::finish(bool ok) {
  if (h_ == INVALID_HANDLE_VALUE) return false;
  avio_flush(io_);
  ok = ok && !failed_ && io_->error >= 0 && FlushFileBuffers(h_);
  if (ok) {
    for (auto& [at, bytes] : front_) ok = ok && put(at, bytes.data(), bytes.size());
  } else if (held_ >= 0) {  // no room for the index: take the start of it off again
    LARGE_INTEGER end;
    end.QuadPart = held_;
    if (!SetFilePointerEx(h_, end, nullptr, FILE_BEGIN) || !SetEndOfFile(h_)) log_warn("recording: couldn't take the unfinished index off");
  }
  close();
  return ok;
}

void RecordingFile::close() {
  if (io_) {
    av_freep(&io_->buffer);
    avio_context_free(&io_);
  }
  if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
  h_ = INVALID_HANDLE_VALUE;
}

}  // namespace gl
