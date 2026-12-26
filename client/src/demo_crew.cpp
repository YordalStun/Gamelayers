#include "demo_crew.h"
#include "gl/util.h"
#include "gl/version.h"

namespace gl {
using json = nlohmann::json;
namespace {
constexpr int64_t kMin = 60'000, kDay = 86'400'000, kMB = 1 << 20, kGB = 1LL << 30;
std::string at(int64_t ms_ago) { return utc_iso(unix_ms() - ms_ago); }
constexpr const char* kInvite = "friends.example.net/K7QF-9TMB-X4/ABCDEFGHJKLMNPQRSTUV";
}  // namespace

CrewData demo_crew(const std::string& match_utc) {
  CrewData c;
  c.ok = c.configured = c.signed_in = c.is_admin = true;
  c.group = "Friday squad";
  c.me = "sam";
  c.name = "Sam";
  c.invite = kInvite;
  c.cap_bytes = 9 * kGB;
  c.used_bytes = 3 * kGB + 200 * kMB;
  c.pcs = {{true, at(40 * kDay), at(-3600 * kDay)}, {false, at(12 * kDay), at(-3600 * kDay)}};
  auto who = [&](const char* user, const char* name, const char* role, const char* state, const char* id, const char* game, int64_t since, bool ok = true) {
    CrewMember m;
    m.username = user;
    m.name = name;
    m.role = role;
    m.state = state;
    m.game_id = id;
    m.game = game;
    m.since_utc = m.last_seen_utc = at(since);
    m.build_ok = ok;
    c.members.push_back(m);
  };
  who("sam", "Sam", "owner", "idle", "", "", 20 * kMin);
  who("ana", "Ana \U0001F525", "member", "in_game", "lol", "League of Legends", 24 * kMin);
  who("bo", "Big Bo", "member", "queue", "", "", 3 * kMin);
  who("cy", "Cy", "member", "in_game", "cs2", "Counter-Strike 2", 71 * kMin, false);
  who("dee", "Dee", "member", "offline", "", "", 9 * 60 * kMin);

  const int64_t match = parse_utc_iso(match_utc).value_or(unix_ms() - 3 * 60 * kMin);
  auto video = [&](const char* id, const char* user, const char* name, const char* kind, const char* game_id, const char* game, const char* key, int64_t start, int64_t len, int64_t bytes) -> CrewVideo& {
    CrewVideo v;
    v.id = id;
    v.owner = user;
    v.owner_name = name;
    v.kind = kind;
    v.session_id = std::string("s-") + id;
    v.game_id = game_id;
    v.game = game;
    v.match_key = key;
    v.start_utc = v.shared_utc = utc_iso(start);
    v.until_utc = utc_iso(start + 7 * kDay);
    v.duration_ms = len;
    v.bytes = bytes;
    c.videos.push_back(v);
    return c.videos.back();
  };
  video("a1", "ana", "Ana \U0001F525", "multicam", "lol", "League of Legends", "demo-match-1", match + 2000, 31 * kMin, 410 * kMB);
  video("b1", "bo", "Big Bo", "multicam", "lol", "League of Legends", "demo-match-1", match - 1500, 30 * kMin, 395 * kMB);
  video("d3", "dee", "Dee", "clip", "cs2", "Counter-Strike 2", "other-1", unix_ms() - 26 * 60 * kMin, 38'000, 71 * kMB).title = "Ace on Mirage";
  video("s1", "sam", "Sam", "multicam", "lol", "League of Legends", "demo-match-1", match, 31 * kMin, 402 * kMB);
  for (auto& v : c.videos) if (v.kind == "multicam") v.tracks = {"Game", "Discord", "Mic", "Rest of system"};
  // From LAN Mode: the original next to the small copy.
  for (auto& v : c.videos) if (v.id == "a1") { v.lan = true; v.until_utc.clear(); }
  auto& orig = video("e1", "ana", "Ana \U0001F525", "game", "lol", "League of Legends", "demo-match-1", match + 2000, 31 * kMin, 5 * kGB + 700 * kMB);
  orig.session_id = "s-a1";
  orig.lan = true;
  orig.until_utc.clear();
  auto& full = video("a2", "ana", "Ana \U0001F525", "full", "lol", "League of Legends", "older-match", unix_ms() - 2 * kDay, 60'000, 380 * kMB);
  full.range_start_ms = 754'000;
  full.range_end_ms = 814'000;

  auto ask = [&](int64_t id, const char* kind, const char* from, const char* from_name, const char* to, const char* to_name, const char* status, int64_t ago) -> CrewRequest& {
    CrewRequest r;
    r.id = id;
    r.kind = kind;
    r.requester = from;
    r.requester_name = from_name;
    r.owner = to;
    r.owner_name = to_name;
    r.status = status;
    r.created_utc = at(ago);
    r.mine = r.requester == c.me;
    r.for_me = r.owner == c.me;
    c.requests.push_back(r);
    return c.requests.back();
  };
  ask(5, "any", "dee", "Dee", "sam", "Sam", "pending", 35 * kMin).note = "the pentakill from last night please!!";
  auto& range = ask(4, "range", "bo", "Big Bo", "sam", "Sam", "pending", 90 * kMin);
  range.game_id = "lol";
  range.game = "League of Legends";
  range.start_utc = utc_iso(match);
  range.range_start_ms = 1'212'000;
  range.range_end_ms = 1'272'000;
  range.est_bytes = 78 * kMB;
  auto& sending = ask(3, "any", "sam", "Sam", "cy", "Cy", "uploading", 4 * 60 * kMin);
  sending.note = "that 1v4 on Inferno";
  sending.owner_ok = true;
  sending.bytes = 64 * kMB;
  sending.sent_bytes = 41 * kMB;
  auto& here = ask(2, "range", "sam", "Sam", "ana", "Ana \U0001F525", "approved", 2 * kDay);
  here.game_id = "lol";
  here.game = "League of Legends";
  here.start_utc = at(2 * kDay);
  here.range_start_ms = 754'000;
  here.range_end_ms = 814'000;
  here.upload_id = "a2";
  ask(1, "any", "sam", "Sam", "bo", "Big Bo", "declined", 4 * kDay).note = "the baron steal";
  return c;
}

void demo_transfers(TransferBoard& b) {
  auto put = [&](const char* key, bool up, const char* title, const char* with, Transfer::State s, int64_t done, int64_t total, double rate, const char* note = "") {
    Transfer t;
    t.key = key;
    t.up = up;
    t.title = title;
    t.with = with;
    t.state = s;
    t.done = done;
    t.total = total;
    t.rate = rate;
    t.note = note;
    b.put(t);
  };
  put("b1", false, "League of Legends", "Big Bo", Transfer::Running, 171 * kMB, 395 * kMB, 6.4 * kMB);
  put("game:x", true, "League of Legends", "your view, 720p", Transfer::Preparing, 620, 1000, 0);
  put("clip:1", true, "Triple kill", "", Transfer::Waiting, 0, 0, 0);
  put("clip:2", true, "Ace on Dust II", "Dee", Transfer::Done, 58 * kMB, 58 * kMB, 0);
}

json demo_played(const std::string& match_utc) {
  const int64_t start = parse_utc_iso(match_utc).value_or(unix_ms() - 3 * 60 * kMin);
  auto moments = [](std::initializer_list<std::pair<int64_t, const char*>> l) {
    json out = json::array();
    for (auto& [t, label] : l) out.push_back({{"t", t * 1000}, {"label", label}, {"weight", "high"}, {"source", "api"}});
    return out;
  };
  auto one = [&](const char* user, const char* name, const char* game_id, const char* game, const char* key, int64_t from, int64_t len, json score, json ms) {
    return json{{"owner", user}, {"owner_name", name}, {"session_id", std::string("s-") + user[0] + "1"}, {"game_id", game_id}, {"game", game}, {"match_key", key}, {"start_ms", from}, {"duration_ms", len},
                {"score", std::move(score)}, {"moments", std::move(ms)}};
  };
  return {{"played", {one("ana", "Ana \U0001F525", "lol", "League of Legends", "demo-match-1", start + 2000, 31 * kMin, {{"champion", "Jinx"}, {"kills", 11}, {"deaths", 4}, {"assists", 6}},
                          moments({{212, "Kill"}, {431, "Kill"}, {640, "Double kill"}, {905, "Death"}, {1120, "Kill"}, {1388, "Triple kill"}, {1700, "Kill"}})),
                      one("bo", "Big Bo", "lol", "League of Legends", "demo-match-1", start - 1500, 30 * kMin, {{"champion", "Thresh"}, {"kills", 2}, {"deaths", 6}, {"assists", 21}},
                          moments({{350, "Kill"}, {980, "Assist"}, {1544, "Kill"}})),
                      one("cy", "Cy", "cs2", "Counter-Strike 2", "other-2", start - 9 * kMin, 41 * kMin, {{"map_name", "Mirage"}, {"kills", 19}, {"deaths", 14}, {"assists", 3}}, json::array())}}};
}

std::map<std::string, json> demo_admin() {
  const int build = this_build().build;
  const json test = {{"tested_utc", at(3 * kDay)},
                     {"codecs", {{"h264", {{"encoder", "libx264"}, {"ok", true}, {"speed", 5.2}}}, {"hevc", {{"encoder", "libx265"}, {"ok", true}, {"speed", 1.9}}},
                                 {"av1", {{"encoder", "libsvtav1"}, {"ok", true}, {"speed", 1.4}}}}}};
  const json encoding = {{"available", true}, {"state", "Making it smaller"}, {"current", "Ana's League of Legends"}, {"progress", 0.46}, {"testing", false}, {"test", test},
                         {"running_now", true}, {"waiting", 3}, {"waiting_bytes", 1180 * kMB}, {"done", 27}, {"saved_bytes", 6 * kGB + 410 * kMB}};
  const json media = {{"cap_bytes", 55 * kGB}, {"used_bytes", 21 * kGB}, {"multicam_bytes", 18 * kGB}, {"multicam_share_bytes", 45 * kGB}, {"full_bytes", 3 * kGB}, {"full_reserve_bytes", 10 * kGB}};
  std::map<std::string, json> p;

  json o = {{"build", build}, {"users", 5}, {"groups", 1}, {"media", media}, {"retention_days", 7}, {"address", "friends.example.net"}, {"has_owner", true}, {"uptime_s", 12 * 86400 + 7300},
            {"machine", {{"os", "Ubuntu 24.04"}, {"cores", 4}, {"cpu_pct", 34}, {"ram_total", 8 * kGB}, {"ram_free", 5 * kGB}, {"ram_self", 60 * kMB}, {"disk_total", 160 * kGB}, {"disk_free", 96 * kGB}}},
            {"transfers", json::array({{{"who", "Big Bo"}, {"what", "Sam's League of Legends"}, {"sending", false}, {"done_bytes", 171 * kMB}, {"bytes", 395 * kMB}, {"bytes_per_s", 6 * kMB}},
                                       {{"who", "Cy"}, {"what", "a clip for Sam"}, {"sending", true}, {"done_bytes", 41 * kMB}, {"bytes", 64 * kMB}, {"bytes_per_s", 2 * kMB}}})},
            {"traffic", {{"in_bps", 2 * kMB}, {"out_bps", 6 * kMB}, {"month_in", 41 * kGB}, {"month_out", 87 * kGB}}}, {"online", 4}, {"requests_open", 3},
            {"alerts", json::array({{{"level", "gold"}, {"text", "On a different version than the server: Cy."}}})}, {"encoding", encoding},
            {"update", {{"build", build}, {"state", "idle"}, {"trouble", ""}, {"holding", ""}, {"newest", build + 9}, {"notes", ""}, {"done_bytes", 0}, {"bytes", 0}, {"failed", 0}, {"looked_utc", at(20 * kMin)}, {"by_itself", false}}}};
  p["/admin/overview"] = o;

  json users = json::array();
  auto user = [&](const char* u, const char* n, bool admin, const char* state, const char* game, int64_t used, int64_t seen, int pcs, bool temp = false) {
    json devices = json::array();
    for (int i = 0; i < pcs; ++i) devices.push_back({{"fingerprint", std::string(8, (char)('a' + i))}, {"revoked", false}, {"bound", true}, {"added_utc", at(40 * kDay)}, {"expires_utc", at(-3600 * kDay)}});
    users.push_back({{"username", u}, {"name", n}, {"role", admin ? "owner" : "member"}, {"is_admin", admin}, {"temp_password", temp}, {"weekly_cap_bytes", 9 * kGB}, {"used_bytes", used},
                     {"state", state}, {"game", game}, {"last_seen_utc", at(seen)}, {"joined_utc", at(40 * kDay)}, {"devices", devices}, {"group_id", 1}, {"client_build", build}});
  };
  user("sam", "Sam", true, "idle", "", 3 * kGB + 200 * kMB, 0, 2);
  user("ana", "Ana \U0001F525", false, "in_game", "League of Legends", 5 * kGB, 0, 1);
  user("bo", "Big Bo", false, "queue", "", 8 * kGB + 100 * kMB, 0, 1);
  user("cy", "Cy", false, "in_game", "Counter-Strike 2", 2 * kGB, 0, 1);
  user("dee", "Dee", false, "offline", "", 700 * kMB, 9 * 60 * kMin, 1, true);
  p["/admin/users"] = {{"users", users}, {"crews", json::array({{{"id", 1}, {"name", "Friday squad"}, {"invite", kInvite}, {"members", 5}}})}, {"max_members", 5},
                       {"share_bytes", 45 * kGB}, {"share_given_bytes", 45 * kGB}};

  json st = media;
  st["retention_days"] = 7;
  st["files"] = json::array();
  auto file = [&](const char* id, const char* who, const char* kind, const char* game, const char* title, int64_t bytes, int64_t orig, int64_t ago) {
    st["files"].push_back({{"id", id}, {"who", who}, {"kind", kind}, {"game", game}, {"game_id", ""}, {"title", title}, {"bytes", bytes}, {"bytes_expected", bytes}, {"status", "ready"},
                           {"shared_utc", at(ago)}, {"until_utc", at(ago - 7 * kDay)}, {"encode_state", orig ? "done" : ""}, {"encode_note", ""}, {"orig_bytes", orig}});
  };
  file("a1", "Ana \U0001F525", "multicam", "League of Legends", "", 410 * kMB, 0, 2 * 60 * kMin);
  file("b1", "Big Bo", "multicam", "League of Legends", "", 395 * kMB, 0, 2 * 60 * kMin);
  file("d3", "Dee", "clip", "Counter-Strike 2", "Ace on Mirage", 71 * kMB, 0, 26 * 60 * kMin);
  file("a2", "Ana \U0001F525", "full", "League of Legends", "", 380 * kMB, 0, 2 * kDay);
  file("c9", "Cy", "multicam", "Counter-Strike 2", "", 262 * kMB, 518 * kMB, 3 * kDay);
  auto lan = [&](const char* id, const char* who, const char* game, int64_t bytes, int64_t len, int64_t ago) {
    const json row = {{"id", id}, {"who", who}, {"kind", "game"}, {"lan", true}, {"game", game}, {"game_id", ""}, {"title", ""}, {"bytes", bytes}, {"bytes_expected", bytes}, {"status", "ready"},
                                             {"start_utc", at(ago)}, {"duration_ms", len}, {"shared_utc", at(ago - len)}, {"until_utc", ""}, {"encode_state", ""}, {"encode_note", ""}, {"orig_bytes", 0}};
    st["files"].insert(st["files"].begin(), row);
  };
  lan("f1", "Cy", "Counter-Strike 2", 8 * kGB + 210 * kMB, 44 * kMin, 3 * 60 * kMin);
  lan("f2", "Big Bo", "League of Legends", 5 * kGB + 460 * kMB, 30 * kMin, 95 * kMin);
  lan("f3", "Ana \U0001F525", "League of Legends", 5 * kGB + 700 * kMB, 31 * kMin, 95 * kMin);
  p["/admin/storage"] = st;

  const int64_t kTB = 1024 * kGB;
  json here = json::array();
  auto guest = [&](const char* u, const char* n, const char* state, const char* game, const char* over, int mbps, int64_t waiting, int64_t waiting_bytes, int64_t games, int64_t bytes, int64_t seen = 0) {
    here.push_back({{"username", u}, {"name", n}, {"state", state}, {"game", game}, {"last_seen_utc", at(seen)}, {"client_build", build}, {"found", *over != 0}, {"over", over}, {"mbps", mbps}, {"waiting", waiting},
                    {"waiting_bytes", waiting_bytes}, {"games", games}, {"bytes", bytes}});
  };
  guest("ana", "Ana \U0001F525", "in_game", "League of Legends", "cable", 944, 1, 3 * kGB + 300 * kMB, 9, 61 * kGB);
  guest("bo", "Big Bo", "in_game", "League of Legends", "wifi", 61, 0, 0, 9, 58 * kGB);
  guest("cy", "Cy", "queue", "", "cable", 938, 0, 0, 7, 52 * kGB);
  guest("dee", "Dee", "offline", "", "", 0, 2, 14 * kGB, 5, 37 * kGB, 25 * kMin);
  guest("sam", "Sam", "idle", "", "same", 0, 0, 0, 8, 55 * kGB);
  p["/admin/lan"] = {{"on", true}, {"since_utc", at(7 * 60 * kMin)}, {"port", 8443}, {"problem", ""}, {"disk_free", 3 * kTB + 100 * kGB}, {"disk_total", 4 * kTB}, {"keep_free", 2 * kGB},
                     {"folder", "D:\\Lobby Tapes"}, {"addresses", json::array({"192.168.1.20"})}, {"games", 38}, {"bytes", 263 * kGB}, {"people", here},
                     {"transfers", json::array({{{"who", "Ana \U0001F525"}, {"what", "a full-quality game"}, {"sending", true}, {"done_bytes", 2 * kGB + 400 * kMB}, {"bytes", 5 * kGB + 700 * kMB}, {"bytes_per_s", 104 * kMB}}})}};

  const json settings = {{"public_address", "friends.example.net"}, {"address", "friends.example.net"}, {"media_cap_gb", 55.0}, {"full_reserve_gb", 10.0}, {"member_cap_gb", 9.0},
                         {"retention_days", 7}, {"max_members", 5}, {"in_mbps", 0.0}, {"out_mbps", 20.0}, {"encode_on", true}, {"encode_start", "01:00"}, {"encode_end", "07:00"},
                         {"encode_wait_games", true}, {"encode_codec", "h264"}, {"encode_height", 720}, {"encode_fps", 30}, {"encode_quality", "balanced"}, {"encode_kbps", 0}, {"utc_offset_min", 60}};
  p["/admin/settings"] = settings;

  json en = encoding;
  en["settings"] = settings;
  en["recent"] = json::array({{{"who", "Cy"}, {"game", "Counter-Strike 2"}, {"state", "done"}, {"note", ""}, {"before", 518 * kMB}, {"after", 262 * kMB}, {"utc", at(80 * kMin)}},
                              {{"who", "Big Bo"}, {"game", "League of Legends"}, {"state", "done"}, {"note", ""}, {"before", 402 * kMB}, {"after", 231 * kMB}, {"utc", at(110 * kMin)}},
                              {{"who", "Dee"}, {"game", "League of Legends"}, {"state", "skipped"}, {"note", "It was already small"}, {"before", 90 * kMB}, {"after", 90 * kMB}, {"utc", at(140 * kMin)}}});
  p["/admin/encoding"] = en;

  p["/admin/log"] = {{"entries", json::array({{{"utc", at(35 * kMin)}, {"who", "Sam"}, {"what", "started encoding now"}},
                                              {{"utc", at(1 * kDay)}, {"who", "Sam"}, {"what", "changed the speed limit for downloading to 20 Mb/s"}},
                                              {{"utc", at(2 * kDay)}, {"who", "Dee"}, {"what", "joined Friday squad"}},
                                              {{"utc", at(40 * kDay)}, {"who", "Sam"}, {"what", "became the owner"}}})}};
  return p;
}

JoinInfo demo_invite() {
  JoinInfo i;
  i.kind = "crew";
  i.crew = "Friday squad";
  i.members = {"Sam", "Ana \U0001F525", "Big Bo"};
  i.seats_left = 2;
  i.server_build = this_build().build;
  return i;
}

}  // namespace gl
