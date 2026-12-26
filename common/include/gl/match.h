#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gl {
struct Marker;

// Are two recordings' match keys the same match? League keys are exact (a
// hash of everyone in the lobby). CS2 keys carry a moment both players saw
// (see cs2::Anchor): same map, mode and round, at nearly the same time.
bool same_match(const std::string& mine, const std::string& theirs);

// How to line up their recording with mine without trusting either PC's
// clock: my recording time = their recording time + this. Only for keys that
// carry a shared moment (CS2); nothing for League, which uses start times.
std::optional<int64_t> shared_moment_offset(const std::string& mine, const std::string& theirs);

// Where the game's own clock stands at zero on a recording (its time in ms, may be before the start),
// from the moments the game reported. Two recordings of one match line up exactly on it.
std::optional<int64_t> game_clock_zero(const std::vector<Marker>& markers);

// Several videos next to each other: how fast one has to play to get back in step when it's `ahead_ms`
// ahead (or behind, below zero). `rate` is what it plays at now: small differences are left alone.
float catch_up_rate(int64_t ahead_ms, float rate);

}  // namespace gl
