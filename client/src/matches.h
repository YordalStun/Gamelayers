#pragma once
#include <functional>
#include <string>
#include <vector>
#include "gl/util.h"

namespace gl {

// Where matches live: the recordings folder and, if one was chosen, the archive folder.
// Each match is a folder of its own with a session.json in it.
using MatchFolders = std::vector<fs::path>;

// The folder of every match, newest first. One that is being moved shows up once.
std::vector<fs::path> match_dirs(const MatchFolders& folders);

// Whether both are on the same drive, so moving is only a new name.
bool same_volume(const fs::path& a, const fs::path& b);

// Moves a match into another folder. Between drives it is copied under a temporary name and checked
// first, and only then does the original go, so stopping half-way (or a power cut) loses nothing.
// false: it stayed where it was (*err says why: "cancelled", or in use by the player, no room, ...).
bool move_match(const fs::path& dir, const fs::path& folder, const std::function<bool()>& cancel, std::string* err,
                bool other_drive = false);  // true: do it the long way even on one drive (for the self-test)

// Cleans up after a move that a power cut or crash broke off.
void finish_moves(const fs::path& recordings, const fs::path& archive);

}  // namespace gl
