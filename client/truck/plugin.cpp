// LobbyTapesTruck.dll: a small add-on for Euro Truck Simulator 2, through the game's own official kit
// (third_party/scs-sdk). The app puts it in the game's plugins folder when its game pack is downloaded and
// takes it away with the pack. It says what happens (jobs, fines, damage, speed) to a port on this PC, and
// does nothing else: it reads no files, changes nothing in the game and never waits for anybody.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "scssdk_telemetry.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "common/scssdk_telemetry_common_gameplay_events.h"
#include "common/scssdk_telemetry_truck_common_channels.h"

namespace {
constexpr int kPort = 29173;
SOCKET g_out = INVALID_SOCKET;
sockaddr_in g_to{};
float g_speed = 0, g_wear[4] = {};
bool g_paused = true;
ULONGLONG g_said = 0;

void say(const std::string& json) {
  if (g_out != INVALID_SOCKET) sendto(g_out, json.data(), (int)json.size(), 0, reinterpret_cast<sockaddr*>(&g_to), sizeof g_to);
}

std::string quoted(const char* t) {
  std::string o = "\"";
  for (; t && *t && o.size() < 400; ++t) {
    const unsigned char c = (unsigned char)*t;
    if (c == '"' || c == '\\') { o += '\\'; o += *t; }
    else if (c >= 0x20) o += *t;
  }
  return o + "\"";
}

// {"event":"job.delivered","revenue":1200, ...}: all that the game tells about it.
std::string telling(const char* what, const scs_named_value_t* a) {
  std::string o = "{\"event\":" + quoted(what);
  char n[64];
  for (; a && a->name; ++a) {
    if (a->index != SCS_U32_NIL) continue;  // one of a list: nothing we need
    std::string v;
    switch (a->value.type) {
      case SCS_VALUE_TYPE_bool: v = a->value.value_bool.value ? "true" : "false"; break;
      case SCS_VALUE_TYPE_s32: v = std::to_string(a->value.value_s32.value); break;
      case SCS_VALUE_TYPE_u32: v = std::to_string(a->value.value_u32.value); break;
      case SCS_VALUE_TYPE_s64: v = std::to_string(a->value.value_s64.value); break;
      case SCS_VALUE_TYPE_u64: v = std::to_string(a->value.value_u64.value); break;
      case SCS_VALUE_TYPE_float: std::snprintf(n, sizeof n, "%.4f", (double)a->value.value_float.value); v = n; break;
      case SCS_VALUE_TYPE_string: v = quoted(a->value.value_string.value); break;
      default: continue;
    }
    o += "," + quoted(a->name) + ":" + v;
  }
  return o + "}";
}

SCSAPI_VOID on_event(const scs_event_t event, const void* const info, const scs_context_t) {
  if (event == SCS_TELEMETRY_EVENT_paused || event == SCS_TELEMETRY_EVENT_started) {
    g_paused = event == SCS_TELEMETRY_EVENT_paused;
    say(std::string("{\"event\":\"") + (g_paused ? "paused" : "started") + "\"}");
  } else if (event == SCS_TELEMETRY_EVENT_gameplay) {
    const auto* e = static_cast<const scs_telemetry_gameplay_event_t*>(info);
    say(telling(e->id, e->attributes));
  } else if (event == SCS_TELEMETRY_EVENT_configuration) {
    const auto* c = static_cast<const scs_telemetry_configuration_t*>(info);
    if (std::strcmp(c->id, SCS_TELEMETRY_CONFIG_job) == 0) say(telling("job", c->attributes));
  } else if (event == SCS_TELEMETRY_EVENT_frame_end) {
    const ULONGLONG now = GetTickCount64();
    if (g_paused || now - g_said < 100) return;
    g_said = now;
    char t[200];
    std::snprintf(t, sizeof t, "{\"event\":\"tick\",\"speed\":%.2f,\"damage\":%.4f}", (double)(g_speed < 0 ? -g_speed : g_speed),
                  (double)(g_wear[0] + g_wear[1] + g_wear[2] + g_wear[3]) / 4);
    say(t);
  }
}

SCSAPI_VOID keep(const scs_string_t, const scs_u32_t, const scs_value_t* const v, const scs_context_t where) {
  *static_cast<float*>(where) = v ? v->value_float.value : 0.f;
}
}  // namespace

extern "C" __declspec(dllexport) SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
  if (version != SCS_TELEMETRY_VERSION_1_01 && version != SCS_TELEMETRY_VERSION_1_00) return SCS_RESULT_unsupported;
  const auto* p = static_cast<const scs_telemetry_init_params_v100_t*>(params);
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return SCS_RESULT_generic_error;
  g_out = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  u_long fast = 1;
  ioctlsocket(g_out, FIONBIO, &fast);  // the game never waits for us
  g_to.sin_family = AF_INET;
  g_to.sin_port = htons(kPort);
  g_to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  g_paused = true;
  for (const scs_event_t e : {SCS_TELEMETRY_EVENT_frame_end, SCS_TELEMETRY_EVENT_paused, SCS_TELEMETRY_EVENT_started, SCS_TELEMETRY_EVENT_configuration})
    if (p->register_for_event(e, on_event, nullptr) != SCS_RESULT_ok) return SCS_RESULT_generic_error;
  p->register_for_event(SCS_TELEMETRY_EVENT_gameplay, on_event, nullptr);  // newer than the rest: fine without
  auto want = [&](const char* name, float* where) { p->register_for_channel(name, SCS_U32_NIL, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_no_value, keep, where); };
  want(SCS_TELEMETRY_TRUCK_CHANNEL_speed, &g_speed);
  want(SCS_TELEMETRY_TRUCK_CHANNEL_wear_engine, &g_wear[0]);
  want(SCS_TELEMETRY_TRUCK_CHANNEL_wear_transmission, &g_wear[1]);
  want(SCS_TELEMETRY_TRUCK_CHANNEL_wear_cabin, &g_wear[2]);
  want(SCS_TELEMETRY_TRUCK_CHANNEL_wear_chassis, &g_wear[3]);
  say("{\"event\":\"hello\"}");
  return SCS_RESULT_ok;
}

extern "C" __declspec(dllexport) SCSAPI_VOID scs_telemetry_shutdown(void) {
  say("{\"event\":\"bye\"}");
  if (g_out != INVALID_SOCKET) closesocket(g_out);
  g_out = INVALID_SOCKET;
  WSACleanup();
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
