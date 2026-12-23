#include "testing.h"
#include "gl/first_setup.h"

using namespace gl;

namespace {
DriveInfo drive(const char* root, double free, bool fixed = true) { return {root, free, free * 2, fixed}; }
}  // namespace

TEST("first setup: old matches go to the drive with the most room") {
  CHECK_EQ(archive_drive({drive("C:\\", 400), drive("D:\\", 1600)}, "C:\\"), std::string("D:\\"));
  CHECK_EQ(archive_drive({drive("C:\\", 400), drive("D:\\", 600), drive("E:\\", 1600)}, "C:\\"), std::string("E:\\"));
  // Not worth it: about the same room, hardly any, or not built in.
  CHECK_EQ(archive_drive({drive("C:\\", 400), drive("D:\\", 420)}, "C:\\"), std::string());
  CHECK_EQ(archive_drive({drive("C:\\", 10), drive("D:\\", 40)}, "C:\\"), std::string());
  CHECK_EQ(archive_drive({drive("C:\\", 400), drive("F:\\", 1600, false)}, "C:\\"), std::string());
  CHECK_EQ(archive_drive({drive("C:\\", 400)}, "C:\\"), std::string());
  CHECK_EQ(root_of("d:\\Videos"), std::string("D:\\"));
  CHECK_EQ(root_of("\\\\nas\\videos"), std::string());
}

TEST("first setup: the space slider covers 5 GB to everything, in round steps") {
  CHECK_EQ(slider_gb(0, 412), 5);
  CHECK_EQ(slider_gb(1, 412.7), 410);
  CHECK_EQ(slider_gb(1, 1612), 1600);
  for (double max : {30.0, 412.0, 1612.0, 7300.0})
    for (int i = 0; i <= 100; ++i) {
      const int gb = slider_gb(i / 100.0, max);
      CHECK(gb >= 5 && gb <= max);
      if (i) CHECK(gb >= slider_gb((i - 1) / 100.0, max));
      if (max >= 100 && gb >= 10) CHECK_EQ(gb % 5, 0);  // single GBs only when there are few of them
      CHECK(std::abs(slider_pos(gb, max) - i / 100.0) < 0.09);  // the knob stays under the mouse
    }
  CHECK_EQ(slider_gb(1, 6.5), 6);  // a nearly full drive
  CHECK_EQ(slider_gb(0.5, 3.5), 3);
  CHECK(slider_pos(50, 5) == 1);
  CHECK_EQ(suggested_archive_gb(1600), 800);
  CHECK_EQ(suggested_archive_gb(12), 6);
  CHECK_EQ(suggested_archive_gb(6), 5);
}

TEST("first setup: sizes and hours in words") {
  CHECK_EQ(space_text(180), std::string("180 GB"));
  CHECK_EQ(space_text(1640), std::string("1.6 TB"));
  CHECK_EQ(space_text(999.9), std::string("999 GB"));
  CHECK_EQ(hours_text(100, 4.7, false), std::string("about 20 hours of matches"));
  CHECK_EQ(hours_text(300, 1.6, true), std::string("about 180 hours, shrunk"));
  CHECK_EQ(hours_text(5, 4.7, false), std::string("about an hour of matches"));
  Config c = Config::defaults();
  CHECK(hour_gb(c) > 4.4 && hour_gb(c) < 5);
  c.archive_codec = "av1";
  CHECK(hour_gb_archived(c) < hour_gb(c) / 2);
  c.archive_enabled = false;
  CHECK(hour_gb_archived(c) == hour_gb(c));
}

TEST("first setup: safe settings are light and don't shrink anything untested") {
  Config c = Config::defaults();
  apply_safe(c, true);
  CHECK_EQ(std::string(matching_template(c)->id), std::string("scuttle"));
  CHECK(!c.archive_enabled);
  CHECK_EQ(c.theme, std::string("forest"));
  apply_safe(c, false);
  CHECK_EQ(c.theme, std::string("low"));
}

TEST("first setup: the user name comes from the name") {
  CHECK_EQ(username_from("Nova"), std::string("nova"));
  CHECK_EQ(username_from("Nova Ray", 1), std::string("novaray2"));
  CHECK_EQ(username_from("Zo\xC3\xAB"), std::string("zoe"));
  CHECK_EQ(username_from("\xC3\x96mer \xF0\x9F\x94\xA5"), std::string("omer"));
  CHECK_EQ(username_from("\xE3\x83\x8E\xE3\x83\x90"), std::string("player"));
  CHECK_EQ(username_from("X"), std::string("playerx"));
  CHECK(username_from("a very long name with many letters in it", 7).size() <= 32);
}

TEST("first setup: what is kept in the settings file") {
  Config c = Config::defaults();
  c.archive_dir = "D:\\LobbyTapes archive";
  c.archive_cap_gb = 800;
  c.theme = "low";
  c.animations = false;
  const Config d = config_from_json(config_to_json(c));
  CHECK_EQ(d.archive_dir, c.archive_dir);
  CHECK_EQ(d.archive_cap_gb, 800);
  CHECK_EQ(d.theme, std::string("low"));
  CHECK(!d.animations);
  CHECK_EQ(config_from_json({{"general", {{"theme", "something else"}}}}).theme, std::string("forest"));
}
