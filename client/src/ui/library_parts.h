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
constexpr UINT_PTR TIMER_PLAYHEAD = 1, TIMER_TOAST = 2, TIMER_CREW_ANIM = 3, TIMER_CREW_POLL = 4, TIMER_BAR = 5;

enum LibraryHit {
  H_NONE, H_BACK, H_GAME, H_MATCH, H_SETTINGS, H_CREW, H_ROOT, H_UPDATE, H_PLAY, H_TIMELINE, H_FRAME, H_MARKER,
  H_FOLDER, H_EXTERNAL, H_DELETE, H_REFRESH, H_CLIP_MODE, H_CLIP_IN, H_CLIP_OUT, H_CLIP_SAVE, H_CLIP_CANCEL,
  H_CLIP_PREVIEW, H_STRIP, H_STEP, H_SET_IN, H_SET_OUT, H_UNDO, H_FULL, H_SOUND, H_FADER, H_MUTE, H_MIX_RESET,
  H_PIECE, H_WHOLE, H_SAVE_NAME, H_SAVE_DISCORD, H_SAVE_QUALITY, H_SAVE_FORMAT, H_SAVE_FOLDER, H_SAVE_GO, H_SAVE_STOP, H_SAVE_CLOSE,
  H_SAVE_COPY, H_SAVE_SHARE, H_SAVE_SHOW, H_TAB, H_HL_SAVE, H_CLIP_PLAY, H_CLIP_SHOW, H_CLIP_SHARE, H_KEEP,
  H_ANGLE, H_AUDIO,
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
bool shows_kda(const nlohmann::json& stats);
std::wstring headline(const nlohmann::json& stats);     // the champion in League, the map in CS2
bool is_kill(const std::string& label);                 // a kill of the player's own, or several
UINT32 marker_color(const Marker& m);
std::wstring when(const Session& s, bool with_time = true);  // "Today, 21:14"
std::wstring tenths(int64_t ms);                        // "5:40.2"
std::filesystem::path thumb_of(const std::wstring& folder, const Session& s);

// What's being dragged with the mouse.
enum Dragged { D_NONE, D_IN, D_OUT, D_LINE, D_STRIP, D_FADER, D_PIECE, D_NAME };
HCURSOR cursor_for(int hit);

constexpr UINT WM_FRAME_READY = WM_APP + 55, WM_CLIP_SAVED = WM_APP + 56;

}  // namespace gl::ui
