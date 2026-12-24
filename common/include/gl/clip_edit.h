#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "gl/session.h"

// The rules of the clip editor, without any screen: where a clip starts and ends, whose view
// is in it when, how loud each sound is in each part, and what a saved clip will look like.
namespace gl {

enum class ClipSound { Game, Discord, Mic, Rest, All };  // All: older recordings with one track only
constexpr int kClipSounds = 5;

struct ClipMix {
  // Rest of system starts at zero: on most PCs Discord is in there too, and would be heard twice.
  std::array<float, kClipSounds> volume{1, 1, 1, 0, 1};
  std::array<bool, kClipSounds> muted{};
  float loud(ClipSound s) const { return muted[(size_t)s] ? 0.f : volume[(size_t)s]; }
  bool discord_twice() const { return loud(ClipSound::Rest) > 0 && loud(ClipSound::Discord) > 0; }
  bool operator==(const ClipMix&) const = default;
};

// Which sound tracks of a recording there's a slider for, in the order they're shown. Never the full mix
// when its parts are there; `All` when they aren't, or when the game's own track stayed silent.
struct ClipTrack {
  int track = 0;                                          // counting the sound tracks, like Session::tracks
  ClipSound kind = ClipSound::All;
  bool operator==(const ClipTrack&) const = default;
};
std::vector<ClipTrack> clip_tracks(const Session& s);
const char* sound_name(ClipSound s);                      // "Game", "Discord", "Mic", "Rest of system", "Everything"
// The same for a friend's video, from the names of its tracks as the server knows them.
std::vector<ClipTrack> clip_tracks(const std::vector<std::string>& names);
// What friends are told the tracks of a recording are. A game whose own track stayed silent isn't called "Game".
std::vector<std::string> track_names(const Session& s);
// What goes into the small copy for friends: the full mix, then each sound a slider needs. Never "Rest of system":
// that's whatever else was playing on this PC, and nobody asked to share it.
struct SharedTrack { int track = 0; std::string name; };
std::vector<SharedTrack> shared_tracks(const Session& s);

// From `at_ms` on (in the match's time) the clip shows `who`, until the next part.
struct ClipPart {
  int64_t at_ms = 0;
  std::string who;          // "" = you
  ClipMix mix;
  float pan = 0.5f;         // which piece of a wide (or tall) screen is seen, 0..1
  bool whole = false;       // all of it, on a blurred copy of itself
  bool operator==(const ClipPart&) const = default;
};

class ClipEdit {
 public:
  static constexpr int64_t kShortest = 1000;

  ClipEdit() = default;
  ClipEdit(int64_t in, int64_t out, int64_t length);

  int64_t in() const { return in_; }
  int64_t out() const { return out_; }
  int64_t length() const { return length_; }          // of the match
  const std::vector<ClipPart>& parts() const { return parts_; }
  bool crew() const { return parts_.size() > 1 || !parts_[0].who.empty(); }

  // The start or end jumps to this moment. Past the other one? Then the clip keeps its length and moves along.
  void set_in(int64_t t);
  void set_out(int64_t t);
  // While it's being dragged: stops a second before the other end. `begin_change` once before.
  void drag_in(int64_t t);
  void drag_out(int64_t t);
  void begin_change();                                 // everything after this is undone in one go

  int part_at(int64_t t) const;
  const std::string& who_at(int64_t t) const { return parts_[(size_t)part_at(t)].who; }
  // Cuts to someone's view at `t`, until the next cut. A new part starts with the normal mix. False: it already shows them.
  bool cut(int64_t t, const std::string& who);
  void move_cut(int part, int64_t t);                  // the start of a part, dragged
  void change_part(int part, const std::string& who);
  void remove_cut(int part);                           // the part before it goes on
  void one_view(const std::string& who = "");          // out of multicam: no cuts
  ClipMix& mix(int part) { return parts_[(size_t)part].mix; }
  void spread_mix(int part);                           // the same sound on every part of this person
  void set_view(int part, float pan, bool whole);

  bool can_undo() const { return !undo_.empty(); }
  void undo();

  struct Piece { int64_t from_ms = 0, to_ms = 0; int part = 0; };
  std::vector<Piece> pieces() const;                   // what the clip is made of, in order

 private:
  struct State { int64_t in = 0, out = 0; std::vector<ClipPart> parts; bool operator==(const State&) const = default; };
  void tidy();
  int64_t in_ = 0, out_ = kShortest, length_ = kShortest;
  std::vector<ClipPart> parts_{ClipPart{}};
  std::vector<State> undo_;
};

// ---- saving

enum class ClipQuality { Original, High, Medium, Small };
enum class ClipFormat { Mp4, Mp4Av1, Mkv };
constexpr int64_t kDiscordFreeBytes = 20'000'000;      // free accounts, since August 2026; Discord counts in thousands to be safe

const char* to_string(ClipQuality q);                  // "original", "high", ... for the settings file
const char* to_string(ClipFormat f);                   // "mp4", "av1", "mkv"
ClipQuality clip_quality_from(std::string_view s);
ClipFormat clip_format_from(std::string_view s);
// A name a file can have on Windows: "Triple kill: mid?" -> "Triple kill mid". Never empty.
std::string file_name_for(const std::string& title);

struct ClipSaving {                                    // what's chosen in the Save window
  ClipQuality quality = ClipQuality::High;
  ClipFormat format = ClipFormat::Mp4;
  bool discord = false;
};
struct ClipOutput {
  int width = 0, height = 0, fps = 0;
  int video_kbps = 0, audio_kbps = 160;
  bool copy_video = false;                             // cut without encoding again
  int64_t bytes = 0;                                   // about
  int softness = 0;                                    // 0 good, 1 a little soft, 2 soft, 3 blurry: too long for the limit
};
// `video_kbps` of the source tells how big "Original" gets. `one_view`: nothing needs drawing over, so it can be copied.
ClipOutput plan_clip(const ClipSaving& s, int64_t length_ms, int src_w, int src_h, int src_fps, int src_kbps, bool one_view, int limit_bytes = (int)kDiscordFreeBytes);

// Which piece of a w x h picture fills a frame of `aspect`, moved by `pan` (0..1). Never stretched.
struct CropRect { int x = 0, y = 0, w = 0, h = 0; };
CropRect crop_to_fill(int w, int h, double aspect, float pan);

// Where the picture itself is inside a video's frame, from `at_ms` on. A game that changes its size part-way
// leaves bars in the one video friends get, and nobody wants to see those.
struct PictureSpan {
  int64_t at_ms = 0;
  CropRect r;                                          // w = 0: the whole frame
  bool operator==(const PictureSpan& o) const { return at_ms == o.at_ms && r.x == o.r.x && r.y == o.r.y && r.w == o.r.w && r.h == o.r.h; }
};
std::string spans_to_text(const std::vector<PictureSpan>& s);     // kept inside the video file
std::vector<PictureSpan> spans_from_text(std::string_view s);     // nothing if it's anything else
CropRect picture_at(const std::vector<PictureSpan>& s, int64_t ms, int w, int h);

}  // namespace gl
