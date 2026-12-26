#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace gl {

// The two kinds of packing in replay files. `most`: more than that is taken for rubbish.
std::optional<std::string> inflate_zlib(std::span<const uint8_t> in, size_t most);  // zlib, with its two header bytes
std::optional<std::string> unpack_bzip2(std::span<const uint8_t> in, size_t most);

}  // namespace gl
