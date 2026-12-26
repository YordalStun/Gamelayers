// Newer versions of the server going in, and coming out again when they don't run (server/src/versions.h).
#include "testing.h"
#include "crypto.h"
#include "db.h"
#include "versions.h"

using namespace gl;
using namespace gl::server;

namespace {
struct Place {
  fs::path root = fs::temp_directory_path() / ("gl_ver_" + random_hex(4)), home = root / "home", data = root / "data";
  Place() {
    std::error_code ec;
    fs::create_directories(home, ec);
    fs::create_directories(data, ec);
    db::Db d((data / "gamelayers.db").string());
    db::migrate(d);
  }
  ~Place() { std::error_code ec; fs::remove_all(root, ec); }
  Versions open() { return Versions(home, data); }
  std::string program() { return read_file(home / kServerFile).value_or(""); }
  // What an installed server looks like. On Linux an update never touches the installed one, so there "home" starts empty.
  void installed(int build) {
    atomic_write(home / kServerFile, "program " + std::to_string(build));
    atomic_write(home / "ffmpeg", "ffmpeg " + std::to_string(build));
  }
  void arrive(int build) {
    auto v = open();
    std::error_code ec;
    fs::create_directories(v.incoming(build) / "licenses", ec);
    atomic_write(v.incoming(build) / kServerFile, "program " + std::to_string(build));
    atomic_write(v.incoming(build) / "ffmpeg", "ffmpeg " + std::to_string(build));
    atomic_write(v.incoming(build) / "licenses" / "one.txt", "yes");
    v.ready(build);
  }
  void update(int next) {  // all the way
    arrive(next);
    auto v = open();
    v.settle();
    v.starting();
    v.confirm(next);
  }
  std::string setting(const char* k) { db::Db d((data / "gamelayers.db").string()); return d.get_setting(k).value_or(""); }
  void set(const char* k, const char* x) { db::Db d((data / "gamelayers.db").string()); d.set_setting(k, x); }
};
}  // namespace

TEST("server versions: an update goes in, and stays once it runs") {
  Place p;
  p.installed(10);
  p.arrive(20);
  auto v = p.open();
  v.settle();
  CHECK_EQ(p.program(), std::string("program 20"));
  CHECK(v.elsewhere());
  CHECK(v.load().trial);
  v.starting();
  v.confirm(19);  // not the one on trial
  CHECK(v.load().trial);
  v.confirm(20);
  auto s = v.load();
  CHECK(!s.trial && s.build == 20 && s.old.empty() && !s.told);
  CHECK(!fs::exists(p.data / "gamelayers.db.before-update"));
  CHECK(fs::exists(p.home / "licenses" / "one.txt"));
  int left = 0;
  for (auto& e : fs::directory_iterator(p.home / "update")) left += e.path().filename() != "state.json";
  CHECK_EQ(left, 0);
}

TEST("server versions: one that doesn't run comes out again") {
  Place p;
  p.installed(10);
  p.update(20);
  p.arrive(30);
  auto v = p.open();
  v.settle();
  CHECK_EQ(p.program(), std::string("program 30"));
  p.set("friend", "joined just now");
  v.take_back();
  CHECK_EQ(p.program(), std::string("program 20"));
  CHECK_EQ(read_file(p.home / "ffmpeg").value_or(""), std::string("ffmpeg 20"));
  auto s = v.load();
  CHECK(s.build == 20 && !s.trial && s.failed == 30 && s.bad == std::vector<int>{30});
  CHECK_EQ(p.setting("friend"), std::string("joined just now"));  // the layout is the same: nothing is lost
  v.forgive(30);
  CHECK(v.load().bad.empty());
}

TEST("server versions: the database goes back too if its layout changed") {
  Place p;
  p.installed(10);
  p.update(20);
  const auto schema = p.setting("schema");
  p.arrive(30);
  auto v = p.open();
  v.settle();
  p.set("schema", "999");
  v.take_back();
  CHECK_EQ(p.setting("schema"), schema);
}

TEST("server versions: the machine goes off while it's on trial") {
  Place p;
  p.installed(10);
  p.update(20);
  p.arrive(30);
  {
    auto v = p.open();
    v.settle();
    v.starting();
  }
  for (int i = 0; i < 2; ++i) {  // it gets one more try, then it's over
    auto v = p.open();
#ifdef _WIN32
    v.begin(30);
#else
    v.begin(10);
#endif
    v.settle();
    CHECK_EQ(p.program(), std::string(i == 0 ? "program 30" : "program 20"));
    v.starting();
  }
  CHECK_EQ(p.open().load().failed, 30);
}

TEST("server versions: the machine goes off while files are being moved") {
  Place p;
  p.installed(10);
  p.update(20);
  p.arrive(30);
  auto v = p.open();
  v.settle();
  // As if it had stopped just before the program itself was moved.
  const auto old = p.home / "update" / v.load().old;
  fs::rename(p.home / kServerFile, p.home / "update" / "x");
  fs::rename(old / kServerFile, p.home / kServerFile);
  auto w = p.open();
#ifdef _WIN32
  w.begin(20);
#else
  w.begin(10);
#endif
  CHECK_EQ(p.program(), std::string("program 20"));
  CHECK_EQ(read_file(p.home / "ffmpeg").value_or(""), std::string("ffmpeg 20"));
  CHECK_EQ(w.load().build, 20);
  CHECK(!w.load().trial);
}

TEST("server versions: a newer one put in by hand wins") {
  Place p;
  p.installed(10);
  p.update(20);
  auto v = p.open();
  v.begin(40);
  CHECK_EQ(v.load().build, 0);
  CHECK(!v.elsewhere());
}

TEST("server versions: fingerprints of files") {
  Place p;
  atomic_write(p.root / "f", "abc");
  CHECK_EQ(crypto::sha256_file(p.root / "f"), crypto::sha256_hex("abc"));
  CHECK_EQ(crypto::sha256_file(p.root / "nothing"), std::string());
}
