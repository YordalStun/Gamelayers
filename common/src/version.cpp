#include "gl/version.h"
#include "gl/build_info.h"
#include <format>

namespace gl {

BuildInfo this_build() { return BuildInfo{GL_VERSION, GL_BUILD, GL_COMMIT}; }
std::string version_name() { return GL_VERSION_NAME; }
std::string version_shown() { return std::format("{}, build {} ({})", GL_VERSION_NAME, GL_BUILD, GL_COMMIT); }
std::string version_full() { return GL_VERSION_FULL; }
std::string build_label() { return std::format("Build {}", GL_BUILD); }

nlohmann::json build_to_json(const BuildInfo& b) {
  return {{"version", b.version}, {"build", b.build}, {"commit", b.commit},
          {"full", std::format("{} build {} ({})", b.version, b.build, b.commit)}};
}

std::optional<BuildInfo> build_from_json(const nlohmann::json& j) {
  if (!j.is_object() || !j.contains("build") || !j["build"].is_number_integer()) return std::nullopt;
  BuildInfo b;
  b.build = j["build"].get<int>();
  b.version = j.value("version", "");
  b.commit = j.value("commit", "");
  return b;
}

BuildMatch compare_builds(int client_build, int server_build) {
  if (client_build == server_build) return BuildMatch::Same;
  return client_build < server_build ? BuildMatch::ClientOlder : BuildMatch::ClientNewer;
}

std::string describe_match(BuildMatch m, int c, int s) {
  switch (m) {
    case BuildMatch::Same: return std::format("In sync: client and server are both build {}", c);
    case BuildMatch::ClientOlder: return std::format("Client build {} is older than server build {}. Update the app.", c, s);
    case BuildMatch::ClientNewer: return std::format("Client build {} is newer than server build {}. Update the server.", c, s);
  }
  return {};
}

}  // namespace gl
