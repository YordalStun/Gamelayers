#pragma once
// What the Library's own files share. Not for anyone else.
#include <cmath>
#include <filesystem>
#include <string>
#include <nlohmann/json.hpp>
#include "gl/session.h"
#include "gl/util.h"
#include "ui/canvas.h"
#include "ui/gfx.h"

namespace gl::ui {

constexpr float kHead = 76, kPad = 28, kGap = 18;
constexpr UINT_PTR TIMER_PLAYHEAD = 1, TIMER_TOAST = 2, TIMER_CREW_ANIM = 3, TIMER_CREW_POLL = 4;

enum LibraryHit {
  H_NONE, H_BACK, H_GAME, H_MATCH, H_SETTINGS, H_CREW, H_ROOT, H_UPDATE, H_PLAY, H_TIMELINE, H_FRAME, H_MARKER,
  H_FOLDER, H_EXTERNAL, H_DELETE, H_REFRESH, H_CLIP_MODE, H_CLIP_IN, H_CLIP_OUT, H_CLIP_SAVE, H_CLIP_CANCEL,
  H_CLIP_PREVIEW, H_TAB, H_HL_SAVE, H_CLIP_PLAY, H_CLIP_SHOW, H_CLIP_SHARE, H_KEEP,
  H_ANGLE, H_ASK_FULL, H_AUDIO, H_EXP_MODE, H_EXP_TRACK,
  H_MULTICAM, H_GRID, H_VIEW, H_MATE_WATCH, H_MATE_FULL, H_MATE_KILL
};

inline std::wstring w(const std::string& s) { return widen(s); }
inline int64_t ji(const nlohmann::json& j, const char* k) {
  return j.is_object() && j.contains(k) && j[k].is_number() ? (int64_t)std::llround(j[k].get<double>()) : 0;
}
inline std::string js(const nlohmann::json& j, const char* k) {
  return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
}
std::wstring kda_text(const nlohmann::json& stats);     // "7 / 2 / 9"
std::wstring headline(const nlohmann::json& stats);     // the champion in League, the map in CS2
bool is_kill(const std::string& label);                 // a kill of the player's own, or several
std::filesystem::path thumb_of(const std::wstring& folder, const Session& s);

}  // namespace gl::ui
