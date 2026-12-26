#pragma once
#include <functional>
#include <optional>
#include <string>
#include "gl/update.h"
#include "gl/util.h"
#include "http.h"

// Getting a release from GitHub and putting it in place. Shared by the app, which updates itself, and
// the small setup (client/setup), which gets everything the first time.
namespace gl::update {

inline constexpr char kUnreachable[] = "GitHub can't be reached. This PC may be offline.";

// Our project on GitHub. It was called Gamelayers first: from_github() looks there too when the new name doesn't have it,
// so it doesn't matter which of the two GitHub knows. Paths begin with kRepo.
inline constexpr const char* kRepo = kUpdateRepo;
inline constexpr const char* kOldRepo = kUpdateRepoOld;
HttpResult from_github(HttpRequest r);

// Tests use a server on this PC instead of GitHub: LOBBYTAPES_UPDATE_URL=http://127.0.0.1:<port>/<path>.
// Any other address is ignored, so nothing on a PC can point updates somewhere else that way.
bool testing();
int test_port();  // of that server, 0 without one
int my_build();  // this program's build (tests can pretend to be an older one)

fs::path folder();        // %LOCALAPPDATA%\LobbyTapes\updates
fs::path media_folder();  // %LOCALAPPDATA%\LobbyTapes\media

std::optional<UpdateInfo> newest(std::string* why);

enum class Got { All, Stopped, Failed };
// Downloads what isn't here yet to folder()\<build> and checks every file's fingerprint. What was
// already downloaded is kept, so it can be called again. go_on(done, total) returning false stops it.
Got fetch(const UpdateInfo& u, const std::function<bool(uint64_t, uint64_t)>& go_on, std::string* why);

// A download that's complete and newer than `build`, the newest one if there are more.
std::optional<UpdateInfo> waiting(int build);
fs::path file_of(const UpdateInfo& u, const UpdateFile& f);
bool matches(const fs::path& file, const UpdateFile& f);  // size and fingerprint

void place_media(const UpdateInfo& u);  // after installing: moves its pictures and videos in, removes old ones
void tidy(int build);                   // removes downloads of `build` and older

InstallAttempt last_attempt();
void save_attempt(const InstallAttempt& a);
void forget_attempt();

// The build of a program file, from its version details. 0 if it isn't there.
int build_of(const fs::path& exe);
// The installed app, from the installer's own note in Windows. Empty if it isn't installed.
fs::path installed_app();

// Starts the waiting update's own small setup, which closes the app, installs and opens it again.
// leaving: this program ends by itself right after, so the setup only has to wait for it.
bool start_install(const UpdateInfo& u, bool in_tray, bool leaving);

}  // namespace gl::update
