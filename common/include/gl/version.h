#pragma once
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

namespace gl {

// Every binary (client, server, tests) carries the same build stamp.
// The build number is the commit count, so a client and server built from the
// same commit always show the same number.
struct BuildInfo {
  std::string version;  // e.g. "0.1.0"
  int build = 0;        // e.g. 57
  std::string commit;   // e.g. "a1b2c3d"
};

BuildInfo this_build();
std::string version_name();  // "V0.2 beta", what people see (the file VERSION_NAME)
std::string version_shown(); // "V0.2 beta, build 57 (a1b2c3d)"
std::string version_full();  // "0.1.0 build 57 (a1b2c3d)"
std::string build_label();   // "Build 57"

nlohmann::json build_to_json(const BuildInfo& b);
std::optional<BuildInfo> build_from_json(const nlohmann::json& j);

enum class BuildMatch { Same, ClientOlder, ClientNewer };
BuildMatch compare_builds(int client_build, int server_build);
std::string describe_match(BuildMatch m, int client_build, int server_build);

}  // namespace gl
