#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

namespace gl::packs {

// What a replay file tells, as the events a pack's rules can read, each with when it was.
struct ReplayEvent { int64_t unix_ms = 0; nlohmann::json what; };

// format "storm": Heroes of the Storm. {"event": "start" | "death" | "end", "id", "map", "loop", "me", "hero",
//   "victim", "victim_hero", "mine" (I died), "by_me" (I had a part in it), "won"}
// format "tanks": World of Tanks and World of Warships. {"event": "start" | "end", "id", "map", "me", "vehicle",
//   "won", "draw", "kills", "damage", "survived"}
// path: Heroes keeps them in a folder with the player's number. written_ms: when the file was written, which is
// when the match ended. Nothing if it isn't a replay (yet).
std::optional<std::vector<ReplayEvent>> read_replay(const std::string& format, std::string_view file, const std::string& path, int64_t written_ms, int utc_offset_s);
bool knows_replay(const std::string& format);

}  // namespace gl::packs
