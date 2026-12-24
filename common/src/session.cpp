#include "gl/session.h"
#include <mutex>
#include <algorithm>
#include <format>

namespace gl {
using nlohmann::json;

const char* to_string(MarkerSource s) {
  switch (s) { case MarkerSource::Api: return "api"; case MarkerSource::Template: return "template"; default: return "manual"; }
}
MarkerSource marker_source_from(std::string_view s) {
  if (s == "api") return MarkerSource::Api;
  if (s == "template") return MarkerSource::Template;
  return MarkerSource::Manual;
}
const char* to_string(SessionState s) {
  switch (s) { case SessionState::Recording: return "recording"; case SessionState::Complete: return "complete"; default: return "recovered"; }
}
static SessionState state_from(std::string_view s) {
  if (s == "complete") return SessionState::Complete;
  if (s == "recovered") return SessionState::Recovered;
  return SessionState::Recording;
}

int64_t Session::duration_ms() const {
  int64_t end = 0;
  for (auto& f : files) end = std::max(end, f.start_ms + f.duration_ms);
  return end;
}

std::string Session::next_manual_marker_id() const {
  int n = 0;
  for (auto& m : markers) {
    if (m.id.rfind("m_", 0) == 0) {
      try { n = std::max(n, std::stoi(m.id.substr(2))); } catch (...) {}
    }
  }
  return std::format("m_{:04}", n + 1);
}

bool Session::has_marker(const std::string& id) const {
  return std::any_of(markers.begin(), markers.end(), [&](auto& m) { return m.id == id; });
}

void Session::add_marker(Marker m) {
  if (has_marker(m.id)) return;
  auto it = std::upper_bound(markers.begin(), markers.end(), m.time_ms,
                             [](int64_t t, const Marker& x) { return t < x.time_ms; });
  markers.insert(it, std::move(m));
}

std::vector<Track> default_tracks() {
  return {{0, "Full mix", "mix"}, {1, "Mic", "mic"}, {2, "Discord", "discord"},
          {3, "Game", "game"}, {4, "Rest of system", "system"}, {5, "Everything but your mic", "speakers"}};
}

namespace {
enum : unsigned { kMic = 1, kDiscord = 2, kGame = 4, kRest = 8 };
unsigned sounds_in(const Session& s, int i) {
  if (i < 0 || i >= (int)s.tracks.size()) return 0;
  const std::string& x = s.tracks[(size_t)i].source;
  if (x == "mic") return kMic;
  if (x == "discord") return kDiscord;
  if (x == "game") return kGame;
  if (x == "system") return kRest | kDiscord;
  if (x == "speakers") return kGame | kDiscord | kRest;
  if (x != "mix") return 0;
  if (s.extra.value("mix_no_rest", false)) return kMic | kDiscord | kGame;
  return kGame | kDiscord | kRest | (s.extra.value("mix_has_mic", false) ? kMic : 0u);
}
}  // namespace

bool track_contains(const Session& s, int a, int b) {
  const unsigned x = sounds_in(s, a), y = sounds_in(s, b);
  return a != b && y && (x & y) == y;
}

bool tracks_overlap(const Session& s, int a, int b) { return a != b && (sounds_in(s, a) & sounds_in(s, b)); }

std::vector<int> full_mix_tracks(const Session& s, const std::vector<double>& levels_db) {
  auto at = [&](const char* source) {
    for (size_t i = 0; i < s.tracks.size(); ++i) if (s.tracks[i].source == source) return (int)i;
    return -1;
  };
  const int mic = at("mic"), discord = at("discord"), game = at("game");
  if (at("mix") != 0 || mic < 0) return {};
  const int speakers = std::max(0, at("speakers"));  // recordings from before had them as the first track
  constexpr double kSilent = -60;
  const bool known = levels_db.size() == s.tracks.size();
  const bool no_game = game < 0 || (known && levels_db[(size_t)game] < kSilent && levels_db[(size_t)speakers] >= kSilent);
  if (no_game) return {speakers, mic};
  std::vector<int> out{mic};
  if (discord >= 0) out.push_back(discord);
  out.push_back(game);
  return out;
}

json session_to_json(const Session& s) {
  json files = json::array(), tracks = json::array(), markers = json::array(), hl = json::array();
  for (auto& f : s.files)
    files.push_back({{"name", f.name}, {"start_ms", f.start_ms}, {"duration_ms", f.duration_ms}, {"width", f.width}, {"height", f.height}});
  for (auto& t : s.tracks) tracks.push_back({{"index", t.index}, {"name", t.name}, {"source", t.source}});
  for (auto& m : s.markers)
    markers.push_back({{"id", m.id}, {"time_ms", m.time_ms}, {"source", to_string(m.source)},
                       {"label", m.label}, {"weight", m.weight}, {"detail", m.detail}});
  for (auto& h : s.highlights)
    hl.push_back({{"start_ms", h.start_ms}, {"end_ms", h.end_ms}, {"markers", h.marker_ids},
                  {"label", h.label}, {"kept", h.kept}, {"file", h.file}});
  return {{"schema", s.schema}, {"id", s.id}, {"game_id", s.game_id}, {"game_name", s.game_name},
          {"started_utc", s.started_utc}, {"ended_utc", s.ended_utc}, {"state", to_string(s.state)},
          {"app_build", s.app_build}, {"encoder", s.encoder}, {"files", files}, {"tracks", tracks},
          {"markers", markers}, {"highlights", hl}, {"kept", s.kept}, {"extra", s.extra}};
}

Session session_from_json(const json& j) {
  Session s;
  s.schema = j.value("schema", 1);
  s.id = j.value("id", "");
  s.game_id = j.value("game_id", "");
  s.game_name = j.value("game_name", "");
  s.started_utc = j.value("started_utc", "");
  s.ended_utc = j.value("ended_utc", "");
  s.state = state_from(j.value("state", "recording"));
  s.app_build = j.value("app_build", "");
  s.encoder = j.value("encoder", "");
  s.kept = j.value("kept", false);
  if (j.contains("extra") && j["extra"].is_object()) s.extra = j["extra"];
  for (auto& f : j.value("files", json::array()))
    s.files.push_back({f.value("name", ""), f.value("start_ms", int64_t{0}), f.value("duration_ms", int64_t{0}),
                       f.value("width", 0), f.value("height", 0)});
  for (auto& t : j.value("tracks", json::array()))
    s.tracks.push_back({t.value("index", 0), t.value("name", ""), t.value("source", "")});
  for (auto& m : j.value("markers", json::array())) {
    Marker x;
    x.id = m.value("id", "");
    x.time_ms = m.value("time_ms", int64_t{0});
    x.source = marker_source_from(m.value("source", "manual"));
    x.label = m.value("label", "");
    x.weight = m.value("weight", "normal");
    if (m.contains("detail")) x.detail = m["detail"];
    s.add_marker(std::move(x));
  }
  for (auto& h : j.value("highlights", json::array())) {
    Highlight x;
    x.start_ms = h.value("start_ms", int64_t{0});
    x.end_ms = h.value("end_ms", int64_t{0});
    x.marker_ids = h.value("markers", std::vector<std::string>{});
    x.label = h.value("label", "");
    x.kept = h.value("kept", true);
    x.file = h.value("file", "");
    s.highlights.push_back(std::move(x));
  }
  return s;
}

bool save_session(const fs::path& file, const Session& s, std::string* err) {
  return atomic_write(file, session_to_json(s).dump(2), err);
}

std::optional<Session> load_session(const fs::path& file) {
  auto text = read_file(file);
  if (!text) return std::nullopt;
  try { return session_from_json(json::parse(*text)); } catch (...) { return std::nullopt; }
}

bool edit_session(const fs::path& file, const std::function<void(Session&)>& change) {
  static std::mutex mu;
  std::lock_guard lk(mu);
  auto s = load_session(file);
  if (!s) return false;
  change(*s);
  return save_session(file, *s);
}

bool needs_recovery(const Session& s) { return s.state == SessionState::Recording; }

}  // namespace gl
