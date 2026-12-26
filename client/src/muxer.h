#pragma once
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "ffmpeg.h"
#include "gl/util.h"
#include "recording_file.h"

namespace gl {

struct MuxStream {
  AVCodecContext* codec = nullptr;
  std::string title;       // shown as the track name in players and editors
  std::string language = "und";
};

// Thread-safe writer of a recording. An .mp4 is written in pieces of a second and is an
// ordinary MP4 the moment it's closed (see RecordingFile). An .mkv closes a cluster every 2 s.
// Either way a crash loses at most a couple of seconds.
class Muxer {
 public:
  ~Muxer() { close(); }
  bool open(const fs::path& path, const std::vector<MuxStream>& streams, std::string* err = nullptr);
  // pts/dts in `tb`; `offset` (in tb) is subtracted first, packets before it are dropped.
  void write(int stream, const AVPacket* pkt, AVRational tb, int64_t offset = 0);
  // False if the file couldn't be finished: an .mp4 is then still in pieces (see in_pieces).
  bool close();
  bool is_open() const { return fmt_ != nullptr; }
  int64_t bytes() const;

 private:
  mutable std::mutex mu_;
  AVFormatContext* fmt_ = nullptr;
  RecordingFile file_;  // an .mp4's
  bool mp4_ = false;
  int64_t last_flush_ = 0;
  bool failed_ = false;
  int refused_ = 0;
  std::vector<int64_t> last_dts_;
};

struct MediaInfo {
  int64_t duration_ms = 0;
  int streams = 0;
  int audio_streams = 0;
  int width = 0, height = 0;
  int fps = 0;             // pictures a second it was recorded with, also if some were left out
  std::string video_codec;
  std::string comment;     // what we wrote into it ourselves, see spans_to_text
};
std::optional<MediaInfo> probe(const fs::path& path);
// An .mp4 whose recording never got finished (a crash, a full drive). remux_to_mp4 onto itself repairs it.
bool in_pieces(const fs::path& mp4);

// MKV -> MP4 without re-encoding, then check the MP4 opens with the same
// streams and length. The MKV is only deleted by the caller after this passes.
bool remux_to_mp4(const fs::path& mkv, const fs::path& mp4, std::string* err = nullptr);
// Cut a clip out of a finished MP4 without re-encoding. all_audio=false keeps
// only the first track (the full mix), which every player plays.
// Which audio goes into a cut: `mix` tracks are summed into one new track
// (first, played by default), `copy` tracks are kept as they are. Track numbers
// count audio streams only: 0 = Full mix, 1 = Mic, ... as in Session::tracks.
struct AudioPlan {
  std::vector<int> copy;
  std::vector<int> mix;
  std::string mix_title = "Mix";
  std::vector<std::string> copy_titles;  // optional new names for the copied tracks
  std::vector<int> mono;                 // mixed tracks folded to mono first (a one-sided mic)
  std::vector<float> gain;               // how loud each mixed track is, in the order of `mix`; empty: all as recorded
  bool silent = false;                   // no sound at all
};
// end_ms = INT64_MAX: to the end. Video is copied from the keyframe at or before start. An .mkv or .mp4, by dst's name.
bool cut_with_audio(const fs::path& src, const fs::path& dst, int64_t start_ms, int64_t end_ms, const AudioPlan& plan,
                    std::string* err = nullptr);
// How loud each audio track is (RMS in dBFS, -120 for silence), from the first
// `max_ms` of the file. Tells a silent track from a working one.
std::vector<double> audio_levels_db(const fs::path& file, int64_t max_ms = 600'000);
// Loudness of each audio track (file order) every `win_ms`, in dB clamped to -80..0,
// up to `max_ms`, from `from_ms` on. Used to find which track Windows' player calls which, and to draw the sound.
std::vector<std::vector<float>> audio_envelopes(const std::filesystem::path& file, int64_t max_ms, int win_ms = 50, int64_t from_ms = 0);
bool cut_clip(const fs::path& src, const fs::path& dst, int64_t start_ms, int64_t end_ms, bool all_audio,
              std::string* err = nullptr);

}  // namespace gl
