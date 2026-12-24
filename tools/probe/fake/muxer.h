#pragma once
#include <filesystem>
#include <vector>
namespace gl { std::vector<std::vector<float>> audio_envelopes(const std::filesystem::path& file, int64_t max_ms, int win_ms = 50, int64_t from_ms = 0); }
