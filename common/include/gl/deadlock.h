#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "gl/session.h"

// Deadlock tells nobody what happens while you play. A free community service (deadlock-api.com) knows every match
// afterwards, with each death on the match clock. This turns its answers into moments of a recording. No network in here.
namespace gl::deadlock {

struct Played {              // one match of yours, out of your match history
  int64_t id = 0;
  int64_t start_s = 0;       // unix: when the match was made. The game server starts a fixed while later, see server_s
  int64_t duration_s = 0;    // on the match clock
};
// Your matches that were on while it was recording, the oldest first. server_s: from start_s until the server runs.
std::vector<Played> during(const nlohmann::json& history, int64_t from_ms, int64_t to_ms, double server_s);

// The match clock starts when everyone has loaded: 45 seconds after the server, or two minutes. Only the match's own
// replay knows. This is what to ask for it (SQL), and how to read the answer: seconds, nullopt if it isn't one.
std::string clock_question();
std::optional<double> clock_answer(std::string_view file);

struct Match {
  std::vector<Marker> marks;
  int64_t kills = 0, deaths = 0, assists = 0;
  int64_t hero = 0;
  std::optional<bool> won;
};
// zero_ms: where on the recording the match clock is 0. Without it there are no marks, only the score.
std::optional<Match> read_match(const nlohmann::json& answer, int64_t account, std::optional<int64_t> zero_ms, int64_t length_ms);

}  // namespace gl::deadlock
