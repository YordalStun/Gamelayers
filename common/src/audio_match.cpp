#include "gl/audio_match.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace gl {

double envelope_distance(const Envelope& a, const Envelope& b, int max_lag) {
  double best = std::numeric_limits<double>::max();
  for (int lag = -max_lag; lag <= max_lag; ++lag) {
    double sum = 0;
    int n = 0, both = 0;
    for (int i = 0; i < (int)a.size(); ++i) {
      const int j = i + lag;
      if (j < 0 || j >= (int)b.size()) continue;
      ++both;
      if (a[i] < -70 && b[j] < -70) continue;  // both silent here: says nothing
      sum += std::fabs(a[i] - b[j]);
      ++n;
    }
    if (both == 0) continue;
    best = std::min(best, n ? sum / n : 0.0);
  }
  return best == std::numeric_limits<double>::max() ? 80.0 : best;
}

std::vector<int> match_tracks(const std::vector<Envelope>& file, const std::vector<Envelope>& theirs) {
  const int n = (int)file.size(), m = (int)theirs.size();
  std::vector<int> out(n, -1);
  if (n == 0 || m == 0) return out;
  std::vector<std::vector<double>> d(n, std::vector<double>(m));
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < m; ++j) d[i][j] = envelope_distance(file[i], theirs[j]);

  if (n == m && n <= 8) {
    auto score = [&](const std::vector<int>& p) {
      double s = 0;
      for (int i = 0; i < n; ++i) s += d[i][p[i]];
      return s;
    };
    std::vector<int> p(n), best_p;
    std::iota(p.begin(), p.end(), 0);
    double best = std::numeric_limits<double>::max();
    do {
      const double s = score(p);
      if (s < best) { best = s; best_p = p; }
    } while (std::next_permutation(p.begin(), p.end()));
    // Tracks that sound the same so far can't be told apart: prefer a plain order.
    std::vector<int> ident(n), rev(n);
    std::iota(ident.begin(), ident.end(), 0);
    for (int i = 0; i < n; ++i) rev[i] = n - 1 - i;
    const double slack = 0.25 * n;
    if (score(ident) <= best + slack) return ident;
    if (score(rev) <= best + slack) return rev;
    return best_p;
  }
  // Different counts, or many tracks: closest first.
  std::vector<bool> used(m, false);
  for (int round = 0; round < std::min(n, m); ++round) {
    int bi = -1, bj = -1;
    double bd = std::numeric_limits<double>::max();
    for (int i = 0; i < n; ++i) {
      if (out[i] >= 0) continue;
      for (int j = 0; j < m; ++j)
        if (!used[j] && d[i][j] < bd) { bd = d[i][j]; bi = i; bj = j; }
    }
    if (bi < 0) break;
    out[bi] = bj;
    used[bj] = true;
  }
  return out;
}

}  // namespace gl
