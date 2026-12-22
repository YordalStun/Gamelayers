#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <string>
#include "gl/benchmark.h"

namespace gl {

struct BenchOptions {
  int screen_w = 0, screen_h = 0;  // 0 = the monitor's own size
  double flat_out_s = 1.5;         // each quality: as fast as it goes
  double paced_s = 4.0;            // then a real-time recording
  double disk_s = 1.2;
};

// done: 0..1. text: what is happening, in plain words.
using BenchProgress = std::function<void(double done, const std::string& text)>;

// Records a short made-up scene with the recorder's own scaler, encoder and
// file writer. Blocks for about 10 to 30 seconds: call it off the UI thread.
// The test files go in the recordings folder and are always removed.
BenchResult run_benchmark(const Config& cfg, HMONITOR monitor, const BenchProgress& progress = {},
                          const std::atomic<bool>* cancel = nullptr, const BenchOptions& opt = {});

// Last result, kept in %LOCALAPPDATA%\GameLayers\benchmark.json.
void save_benchmark(const BenchResult& r);
std::optional<BenchResult> load_benchmark();

// `GameLayers.exe --benchmark`: runs it and writes logs\benchmark.log. 0 = a quality was picked.
int run_benchmark_cli();

}  // namespace gl
