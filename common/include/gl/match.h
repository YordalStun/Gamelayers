#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace gl {

// Are two recordings' match keys the same match? League keys are exact (a
// hash of everyone in the lobby). CS2 keys carry a moment both players saw
// (see cs2::Anchor): same map, mode and round, at nearly the same time.
bool same_match(const std::string& mine, const std::string& theirs);

// How to line up their recording with mine without trusting either PC's
// clock: my recording time = their recording time + this. Only for keys that
// carry a shared moment (CS2); nothing for League, which uses start times.
std::optional<int64_t> shared_moment_offset(const std::string& mine, const std::string& theirs);

}  // namespace gl
