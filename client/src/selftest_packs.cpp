// Part of the self-test: plays a game that talks to us in every way a game pack knows, on this PC, and
// looks whether the moments come out. Then the store: the real list from GitHub, and one pack.
#include "selftest_packs.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <mutex>
#include <thread>
#include "gl/pack_engine.h"
#include "http.h"
#include "pack_adapter.h"
#include "pack_store.h"
#include "paths.h"
#include "scssdk_telemetry.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "common/scssdk_telemetry_common_gameplay_events.h"
#include "common/scssdk_telemetry_truck_common_channels.h"

namespace gl {
namespace {
constexpr int kApi = 29341, kStream = 29342, kPackets = 29343, kPosts = 29344;
constexpr const wchar_t* kMemory = L"Local\\LobbyTapesPackTest";

constexpr const char* kPack = R"j({"schema": 2, "id": "test-game", "name": "Test Game", "version": 1, "runs": ["test.exe"],
 "from": {"api": {"kind": "http", "url": "http://127.0.0.1:29341/state", "every_ms": 100},
          "stream": {"kind": "tcp", "port": 29342, "inner": "Data"},
          "packets": {"kind": "udp", "port": 29343},
          "posts": {"kind": "http_in", "port": 29344},
          "memory": {"kind": "memory", "name": "Local\\LobbyTapesPackTest", "size": 64, "every_ms": 20},
          "log": {"kind": "log", "files": ["{game}/Logs/*/game.log"]},
          "replay": {"kind": "replay", "format": "tanks", "files": ["{game}/replays/*.wotreplay"]}},
 "vars": {"me": null},
 "reads": [{"as": "a", "of": "api", "take": {"kills": "/kills"}},
           {"as": "s", "of": "stream", "take": {"event": "/Event", "who": "/Data/Who"}},
           {"as": "u", "of": "packets", "least": 8, "take": {"id": ["u32", 0], "speed": ["f32", 4]}},
           {"as": "p", "of": "posts", "take": {"round": "/round"}},
           {"as": "r", "of": "replay", "take": {"event": "/event", "map": "/map"}},
           {"as": "m", "of": "memory", "least": 8, "take": {"lap": ["i32", 4]}}],
 "rules": [{"on": "a", "when": "rose(a.kills)", "mark": {"label": "Kill {a.kills}", "high": true}},
           {"on": "s", "when": "s.event == 'Goal'", "mark": {"label": "Goal by {s.who}"}},
           {"on": "u", "when": "high(u.speed, 500) - u.speed > 20", "gap_ms": 5000, "mark": {"label": "Crash"}},
           {"on": "p", "when": "changed(p.round)", "mark": {"label": "Round {p.round}"}, "sync": "round {p.round}"},
           {"on": "m", "when": "rose(m.lap)", "mark": {"label": "Lap {m.lap}"}},
           {"on": "r", "mark": {"label": "Battle {r.event}: {r.map}"}},
           {"on": "log", "has": "user", "old": true, "line": "user (\\w+)", "set": {"me": "$1"}},
           {"on": "log", "has": "died", "line": "%me% died", "mark": {"label": "Died"}}],
 "stats": {"kills": "a.kills"}})j";

// One small web page on this PC, for the packs that ask a game.
void answer_once(SOCKET ls, const std::string& body) {
  fd_set rd;
  FD_ZERO(&rd);
  FD_SET(ls, &rd);
  timeval tv{0, 50'000};
  if (select(0, &rd, nullptr, nullptr, &tv) <= 0) return;
  const SOCKET c = accept(ls, nullptr, nullptr);
  if (c == INVALID_SOCKET) return;
  char buf[2048];
  recv(c, buf, sizeof buf, 0);
  const std::string all = std::format("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", body.size(), body);
  send(c, all.data(), (int)all.size(), 0);
  shutdown(c, SD_SEND);
  closesocket(c);
}

SOCKET listener(int port) {
  const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons((u_short)port);
  at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s, (sockaddr*)&at, sizeof at) != 0 || listen(s, 4) != 0) { closesocket(s); return INVALID_SOCKET; }
  return s;
}

// The add-on for Euro Truck Simulator 2, with us as the game: it's loaded and told about a delivery and a crash.
struct TruckGame {
  std::map<scs_event_t, scs_telemetry_event_callback_t> events;
  std::map<std::string, std::pair<scs_telemetry_channel_callback_t, scs_context_t>> channels;
};
TruckGame g_truck;
SCSAPI_RESULT truck_event(const scs_event_t e, const scs_telemetry_event_callback_t f, const scs_context_t) { g_truck.events[e] = f; return SCS_RESULT_ok; }
SCSAPI_RESULT truck_channel(const scs_string_t n, const scs_u32_t, const scs_value_type_t, const scs_u32_t, const scs_telemetry_channel_callback_t f, const scs_context_t c) {
  g_truck.channels[n] = {f, c};
  return SCS_RESULT_ok;
}

void check_truck(const std::function<void(bool, const std::string&, bool)>& check) {
  const auto pack = packs::read_pack(std::string_view(R"j({"schema": 2, "id": "truck-test", "name": "Truck", "version": 1, "runs": ["truck.exe"],
    "from": {"t": {"kind": "udp", "port": 29173, "json": true}},
    "reads": [{"as": "e", "of": "t", "take": {"event": "/event", "money": "/revenue", "cargo": "/cargo", "speed": "/speed", "damage": "/damage"}}],
    "rules": [{"on": "e", "when": "e.event == 'job.delivered'", "mark": {"label": "Delivered {e.cargo} for {e.money}"}},
              {"on": "e", "when": "e.event == 'tick' and e.damage > 0.2", "gap_ms": 60000, "mark": {"label": "Tick {e.speed} {round(e.damage * 100)}"}}]})j"), nullptr);
  const HMODULE dll = LoadLibraryW((paths::exe_dir() / L"LobbyTapesTruck.dll").c_str());
  if (!pack || !dll) return check(false, std::format("the truck add-on loads (error {})", GetLastError()), true);
  const auto init = reinterpret_cast<decltype(&scs_telemetry_init)>(reinterpret_cast<void*>(GetProcAddress(dll, "scs_telemetry_init")));
  const auto stop = reinterpret_cast<decltype(&scs_telemetry_shutdown)>(reinterpret_cast<void*>(GetProcAddress(dll, "scs_telemetry_shutdown")));
  std::mutex mu;
  std::string got;
  PackAdapter ad(*pack, {}, {}, "");
  ad.start([] { return int64_t{0}; }, [&](const Marker& m) { std::lock_guard lk(mu); got += (got.empty() ? "" : ", ") + m.label; }, {});
  Sleep(200);
  scs_telemetry_init_params_v101_t p{};
  p.register_for_event = truck_event;
  p.register_for_channel = truck_channel;
  const bool on = init && stop && init(SCS_TELEMETRY_VERSION_1_01, &p) == SCS_RESULT_ok && g_truck.events.contains(SCS_TELEMETRY_EVENT_gameplay) && g_truck.channels.size() == 5;
  if (on) {
    scs_value_t v{};
    v.type = SCS_VALUE_TYPE_float;
    for (auto& [name, c] : g_truck.channels) {
      v.value_float.value = name == SCS_TELEMETRY_TRUCK_CHANNEL_speed ? -20.f : 0.25f;
      c.first(name.c_str(), SCS_U32_NIL, &v, c.second);
    }
    scs_named_value_t a[4] = {};
    a[0].name = "revenue"; a[0].index = SCS_U32_NIL; a[0].value.type = SCS_VALUE_TYPE_s64; a[0].value.value_s64.value = 9'000'000'000;
    a[1].name = "cargo"; a[1].index = SCS_U32_NIL; a[1].value.type = SCS_VALUE_TYPE_string; a[1].value.value_string.value = "\"Milk\"";
    a[2].name = "list"; a[2].index = 3;
    const scs_telemetry_gameplay_event_t e{SCS_TELEMETRY_GAMEPLAY_EVENT_job_delivered, a};
    g_truck.events[SCS_TELEMETRY_EVENT_gameplay](SCS_TELEMETRY_EVENT_gameplay, &e, nullptr);
    g_truck.events[SCS_TELEMETRY_EVENT_frame_end](SCS_TELEMETRY_EVENT_frame_end, nullptr, nullptr);  // paused: nothing
    Sleep(150);
    g_truck.events[SCS_TELEMETRY_EVENT_started](SCS_TELEMETRY_EVENT_started, nullptr, nullptr);
    g_truck.events[SCS_TELEMETRY_EVENT_frame_end](SCS_TELEMETRY_EVENT_frame_end, nullptr, nullptr);
    for (int i = 0; i < 40; ++i) { { std::lock_guard lk(mu); if (got.find("Tick") != std::string::npos) break; } Sleep(50); }
    stop();
  }
  ad.stop();
  FreeLibrary(dll);
  std::lock_guard lk(mu);
  check(on && got == "Delivered \"Milk\" for 9000000000, Tick 20 25", "the truck add-on tells the app about jobs, speed and damage (" + got + ")", true);
}

}  // namespace

void check_packs(const fs::path& where, const std::function<void(bool, const std::string&, bool)>& check) {
  std::string why;
  const auto pack = packs::read_pack(std::string_view(kPack), &why);
  check(pack.has_value(), "game packs: a pack can be read" + (pack ? "" : ": " + why), true);
  if (!pack) return;
  std::error_code ec;
  fs::remove_all(where, ec);
  fs::create_directories(where / L"Logs" / L"1", ec);
  std::ofstream(where / L"Logs" / L"1" / L"game.log", std::ios::binary) << "user Bob\r\nBob died\r\n";  // from before the recording

  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);
  const HANDLE mem = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 64, kMemory);
  auto* view = mem ? static_cast<uint8_t*>(MapViewOfFile(mem, FILE_MAP_WRITE, 0, 0, 0)) : nullptr;
  auto lap = [&](int32_t n) { if (view) std::memcpy(view + 4, &n, 4); };
  lap(1);
  std::atomic<int> kills{0};
  std::atomic<bool> stop{false};
  std::atomic<int> goals{0};
  const SOCKET api = listener(kApi), stream = listener(kStream);
  std::thread web([&] { while (!stop && api != INVALID_SOCKET) answer_once(api, std::format("{{\"kills\": {}}}", kills.load())); });
  std::thread game([&] {
    SOCKET c = INVALID_SOCKET;
    int sent = 0;
    while (!stop && stream != INVALID_SOCKET) {
      if (c == INVALID_SOCKET) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(stream, &rd);
        timeval tv{0, 50'000};
        if (select(0, &rd, nullptr, nullptr, &tv) > 0) c = accept(stream, nullptr, nullptr);
      } else if (sent < goals) {
        ++sent;
        // Two at once, and one cut in half: a stream has no borders.
        const std::string a = R"({"Event":"Tick","Data":"{}"}{"Event":"Goal","Data":"{\"Who\":)", b = R"(\"Ann\"}"})";
        send(c, a.data(), (int)a.size(), 0);
        Sleep(30);
        send(c, b.data(), (int)b.size(), 0);
      } else Sleep(20);
    }
    if (c != INVALID_SOCKET) closesocket(c);
  });
  const SOCKET out = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  auto drive = [&](float speed) {
    uint8_t b[8] = {1};
    std::memcpy(b + 4, &speed, 4);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons((u_short)kPackets);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(out, (const char*)b, sizeof b, 0, (sockaddr*)&to, sizeof to);
  };
  auto post = [&](int round, const char* token) {
    HttpRequest r;
    r.method = "POST";
    r.host = L"127.0.0.1";
    r.port = kPosts;
    r.path = "/";
    r.body = nlohmann::json{{"round", round}, {"auth", {{"token", token}}}}.dump();
    r.plain_http = true;
    r.timeout_ms = 2000;
    return http(r).status;
  };

  std::mutex mu;
  std::vector<Marker> got;
  nlohmann::json stats;
  const int64_t t0 = steady_ms();
  PackAdapter ad(*pack, {}, {{"game", where}}, "secret");
  ad.start([&] { return steady_ms() - t0; }, [&](const Marker& m) { std::lock_guard lk(mu); got.push_back(m); }, [&](const nlohmann::json& j) { std::lock_guard lk(mu); stats = j; });
  auto has = [&](const std::string& label) { std::lock_guard lk(mu); return std::any_of(got.begin(), got.end(), [&](auto& m) { return m.label == label; }); };
  auto wait = [&](const std::string& label, const std::function<void()>& again = {}) {
    for (int i = 0; i < 80 && !has(label); ++i) { if (again && i % 10 == 9) again(); Sleep(50); }
    return has(label);
  };
  auto say = [&](const char* what, const std::string& label, bool ok) {
    std::string all;
    { std::lock_guard lk(mu); for (auto& m : got) all += (all.empty() ? "" : ", ") + m.label; }
    check(ok, std::format("game packs: {} ({})", what, ok ? label : "only: " + all), true);
  };
  for (int i = 0; i < 40 && post(1, "secret") != 200; ++i) Sleep(50);
  drive(50);
  Sleep(400);  // everybody has seen how it starts

  kills = 1;
  say("a game that's asked over and over", "Kill 1", wait("Kill 1"));
  goals = 1;
  say("a game that sends a stream", "Goal by Ann", wait("Goal by Ann"));
  drive(50);
  Sleep(40);
  drive(2);
  say("a game that sends packets", "Crash", wait("Crash", [&] { drive(50); Sleep(20); drive(2); }));
  post(9, "wrong");
  post(2, "secret");
  say("a game that posts to us, with our token only", "Round 2", wait("Round 2") && !has("Round 9"));
  lap(2);
  say("a game's shared memory", "Lap 2", wait("Lap 2"));
  {
    std::ofstream more(where / L"Logs" / L"1" / L"game.log", std::ios::app | std::ios::binary);
    more << "Ann died\r\nBob di";
    more.flush();
    Sleep(300);
    more << "ed\r\n";
  }
  bool ok = wait("Died");
  // The same file can be renamed while we read it, and a new one is found.
  fs::rename(where / L"Logs" / L"1" / L"game.log", where / L"Logs" / L"1" / L"old.log", ec);
  ok = ok && !ec;
  int died = 0;
  { std::lock_guard lk(mu); died = (int)std::count_if(got.begin(), got.end(), [](auto& m) { return m.label == "Died"; }); }
  say("a game's log, from the line where the recording started", "Died, once", ok && died == 1);
  // A replay that the game saves after a match: what's in it goes back to when it was.
  {
    fs::create_directories(where / L"replays", ec);
    SYSTEMTIME now;
    GetLocalTime(&now);
    const std::string about = std::format("{{\"mapDisplayName\": \"Testland\", \"dateTime\": \"{:02}.{:02}.{:04} {:02}:{:02}:{:02}\"}}", now.wDay, now.wMonth, now.wYear, now.wHour, now.wMinute, now.wSecond);
    std::ofstream f(where / L"replays" / L"1.wotreplay", std::ios::binary);
    for (uint32_t n : {0x11343212u, 1u, (uint32_t)about.size()}) f.write(reinterpret_cast<const char*>(&n), 4);
    f << about;
  }
  const int64_t made = steady_ms() - t0;
  bool replay = false;
  for (int i = 0; i < 240 && !replay; ++i) { replay = has("Battle end: Testland"); Sleep(50); }
  {
    std::lock_guard lk(mu);
    for (auto& m : got) if (m.label == "Battle end: Testland") replay = std::llabs(m.time_ms - made) < 1500;
  }
  say("a game's replay, saved after the match", "Battle end: Testland, where it was", replay);
  const std::string key = ad.match_key();
  check(ad.connected() && key.rfind("pk1|test-game|", 0) == 0, "game packs: a key for the crew's videos (" + key + ")", true);
  const int64_t s0 = steady_ms();
  ad.stop();
  const int64_t took = steady_ms() - s0;
  { std::lock_guard lk(mu); check(stats.value("kills", 0) == 1 && took < 4000, std::format("game packs: the score, and it stops quickly ({} ms)", took), true); }

  stop = true;
  web.join();
  game.join();
  for (SOCKET s : {api, stream, out}) if (s != INVALID_SOCKET) closesocket(s);
  if (view) UnmapViewOfFile(view);
  if (mem) CloseHandle(mem);
  check_truck(check);
  WSACleanup();

  // The store, for real: only a warning, this PC may be offline.
  {
    PackStore store(where / L"packs");
    store.start(nullptr, 0);
    store.look(true);
    for (int i = 0; i < 300 && store.list().looking; ++i) Sleep(100);
    const auto l = store.list();
    const bool list = l.packs.size() > 20;
    check(list, std::format("game packs: the list from GitHub ({} packs{})", l.packs.size(), l.error.empty() ? "" : ": " + l.error), false);
    if (list) {
      store.get("minecraft");
      for (int i = 0; i < 300 && store.item("minecraft")->busy; ++i) Sleep(100);
      const auto i = store.item("minecraft");
      const bool here = i && i->here && store.for_game("javaw.exe", "Minecraft 1.21", "").has_value();
      check(here, "game packs: one of them downloads, and fits its game" + (i && !i->error.empty() ? ": " + i->error : std::string()), false);
      const bool offers = store.offer("RocketLeague.exe", "", "").has_value() && !store.offer("javaw.exe", "Minecraft 1.21", "");
      store.offered("rocket-league");
      check(offers && !store.offer("RocketLeague.exe", "", ""), "game packs: a pack is offered once, and not if it's here", here);  // without GitHub it isn't here
      store.remove("minecraft");
      check(!store.item("minecraft")->here, "game packs: and it can be removed", true);
    }
    store.stop();
  }
  fs::remove_all(where, ec);
}

}  // namespace gl
