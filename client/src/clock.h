#pragma once
#include <windows.h>
#include <cstdint>

namespace gl {
// One clock for video and audio: QueryPerformanceCounter in 100 ns units,
// the same base Windows.Graphics.Capture and WASAPI timestamps use.
inline int64_t qpc_100ns() {
  static const int64_t freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart; }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return (int64_t)((__int128)c.QuadPart * 10'000'000 / freq);
}
}
