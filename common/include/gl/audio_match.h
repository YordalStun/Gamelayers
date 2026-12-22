#pragma once
#include <vector>

namespace gl {

// Loudness over time of one audio track: dB (clamped to -80..0) per short window.
using Envelope = std::vector<float>;

// How different two envelopes are (mean dB gap where either has sound), allowing
// a small time shift so two decoders with different start padding still line up.
double envelope_distance(const Envelope& a, const Envelope& b, int max_lag = 4);

// Pairs each track as stored in the file with the track another reader (Windows)
// calls by some other number, by comparing how they sound. Returns, for each file
// track k, the index into `theirs` (or -1). When several pairings fit about as well
// (tracks that are the same so far), keeps theirs in order, or reversed if that fits.
std::vector<int> match_tracks(const std::vector<Envelope>& file, const std::vector<Envelope>& theirs);

}  // namespace gl
