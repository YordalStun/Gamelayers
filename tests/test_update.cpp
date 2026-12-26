#include "testing.h"
#include "gl/release_key.h"
#include "gl/update.h"

using namespace gl;

static UpdateInfo sample() {
  UpdateInfo u;
  u.build = 140;
  u.version = "0.1.0";
  u.notes = "Crews.\nThe forest.";
  u.files = {{UpdateFile::Setup, "Lobby-Tapes-Setup.exe", "build-140", 2'000'000, std::string(64, 'a')},
             {UpdateFile::App, "LobbyTapes-0.1.0-build140.exe", "build-140", 8'000'000, std::string(64, 'b')},
             {UpdateFile::Media, "setup-1080.mp4", "media-1", 90'000'000, std::string(64, 'c')}};
  return u;
}

TEST("update list: written and read back") {
  auto r = parse_update(format_update(sample()));
  CHECK(r.has_value());
  CHECK_EQ(r->build, 140);
  CHECK_EQ(r->notes, std::string("Crews.\nThe forest."));
  CHECK_EQ(r->files.size(), size_t{3});
  CHECK_EQ(r->total_bytes(), uint64_t{100'000'000});
  CHECK_EQ(r->find(UpdateFile::App)->name, std::string("LobbyTapes-0.1.0-build140.exe"));
  CHECK_EQ(r->files[2].tag, std::string("media-1"));
}

TEST("update list: anything odd is refused") {
  std::string why;
  for (auto bad : {"", "[]", "{}", "<html>Not Found</html>", "{\"build\":5}"}) CHECK(!parse_update(bad, &why));
  auto with = [&](auto change) {
    auto u = sample();
    change(u);
    return parse_update(format_update(u), &why).has_value();
  };
  CHECK(with([](UpdateInfo&) {}));
  for (auto name : {"..\\evil.exe", "../evil.exe", "C:evil.exe", ".hidden.exe", "a b.exe", "", "-x.exe", "evil.exe.", "a/b.exe"})
    CHECK(!with([&](UpdateInfo& u) { u.files[1].name = name; }));
  CHECK(!with([](UpdateInfo& u) { u.files[1].tag = "../x"; }));
  CHECK(!with([](UpdateInfo& u) { u.files[1].size = 0; }));
  CHECK(!with([](UpdateInfo& u) { u.files[2].size = 3ull << 30; }));
  CHECK(!with([](UpdateInfo& u) { u.files[1].sha256 = "abc"; }));
  CHECK(!with([](UpdateInfo& u) { u.files[1].sha256 = std::string(64, 'X'); }));
  CHECK(!with([](UpdateInfo& u) { u.files[1].name = "program.bat"; }));
  CHECK(!with([](UpdateInfo& u) { u.files[2].name = "lobby-tapes-SETUP.exe"; }));  // Windows sees the same file
  CHECK(!with([](UpdateInfo& u) { u.files.erase(u.files.begin()); }));
  CHECK(!with([](UpdateInfo& u) { u.build = 0; }));
}

TEST("update list: a kind of file from a later version is skipped") {
  auto text = format_update(sample());
  text.replace(text.find("\"media\""), 7, "\"smell\"");
  auto r = parse_update(text);
  CHECK(r && r->files.size() == 2);
}

TEST("update: what the splash says while it downloads") {
  CHECK_EQ(download_text(4'400'000, 10'000'000), std::string("4.2 of 9.5 MB"));
  CHECK_EQ(download_text(0, 300ull << 20), std::string("0 of 300 MB"));
  CHECK_EQ(download_text(1300ull << 20, 4300ull << 20), std::string("1.3 of 4.2 GB"));
}

TEST("update: an install that keeps failing stops trying by itself") {
  InstallAttempt a{140, 1, "Crews."};
  a = parse_attempt(format_attempt(a));
  CHECK(a.build == 140 && a.tries == 1 && a.notes == "Crews.");
  CHECK(may_install_by_itself(a, 140));
  a.tries = 2;
  CHECK(!may_install_by_itself(a, 140));
  CHECK(may_install_by_itself(a, 141));  // the next one may
  CHECK_EQ(parse_attempt("nonsense").build, 0);
  CHECK(may_install_by_itself(parse_attempt(""), 1));
}

TEST("update list: the crew server's packages, and an odd one doesn't stop the app") {
  auto u = sample();
  u.servers = {{"win64", "LobbyTapesServer-0.1.0-build140-win64.zip", "build-140", 40'000'000, std::string(64, 'd')},
               {"linux-x64", "LobbyTapesServer-0.1.0-build140-linux-x64.tar.gz", "build-140", 5'000'000, std::string(64, 'e')}};
  auto r = parse_update(format_update(u));
  CHECK(r && r->servers.size() == 2);
  CHECK_EQ(r->files.size(), size_t{3});  // the app doesn't download the server
  CHECK_EQ(r->total_bytes(), uint64_t{100'000'000});
  CHECK_EQ(r->server("linux-x64")->sha256, std::string(64, 'e'));
  CHECK(!r->server("solaris"));
  u.servers[0].name = "../../gl_server.exe";
  u.servers[1].sha256 = "abc";
  r = parse_update(format_update(u));
  CHECK(r && r->servers.empty());
  auto text = format_update(sample());
  text.replace(text.find("\"servers\": []"), 13, "\"servers\": [5,{\"system\":7}]");
  CHECK(parse_update(text).has_value());
}

TEST("release key: exactly 64 bytes, nothing else") {
  const std::string good = std::string(86, 'A') + "==";
  CHECK_EQ(read_64(good)->size(), size_t{64});
  CHECK_EQ(read_64(" " + good + "\r\n")->size(), size_t{64});
  for (auto& bad : {std::string(), std::string("=="), good.substr(1), "A" + good, std::string(88, 'A'), std::string(85, 'A') + "===", std::string(43, 'A') + "-" + std::string(42, 'A') + "==", good + good})
    CHECK(!read_64(bad));
  for (auto& k : kReleaseKeys) CHECK(read_64(k).has_value());
}
