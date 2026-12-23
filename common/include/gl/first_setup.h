#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "gl/benchmark.h"
#include "gl/config.h"

// The thinking behind the first setup's screens, without the screens: what to suggest,
// how the space sliders count, and the short texts. client/src/ui/setup.cpp shows it.
namespace gl {

struct DriveInfo {
  std::string root;          // "D:\"
  double free_gb = 0, total_gb = 0;
  bool fixed = true;         // built in, not a stick or a network drive
};

// Where old matches could go: the built-in drive with the most free space, when it has clearly more
// than the one matches are recorded on. Empty: keep them on the same drive.
std::string archive_drive(const std::vector<DriveInfo>& drives, const std::string& recordings_root);
// "C:\" for "C:\Users\...". Empty for a network folder.
std::string root_of(const std::string& path);

// Space sliders run from 5 GB to what's free, in steps that stay readable. 0..1 along the line.
constexpr double kSliderMinGb = 5;
double slider_pos(double gb, double max_gb);
int slider_gb(double pos, double max_gb);    // 10, 15, 20 ... 100, 110 ... 500, 550 ...
int suggested_archive_gb(double free_gb);
std::string space_text(double gb);           // "180 GB", "1.6 TB"

// GB for an hour of matches: as recorded, and after shrinking.
double hour_gb(const Config& c);
double hour_gb_archived(const Config& c);
std::string hours_text(double gb, double gb_an_hour, bool shrunk);  // "about 40 hours of matches"

// Settings that work on nearly every PC, for who doesn't want the test.
void apply_safe(Config& c, bool good_graphics);

// Short texts next to the suggestion.
std::string archive_takes(double speed);                 // "about 8 minutes", for an hour of matches
std::string archive_note(const BenchResult& r);          // "H.266 works, but is too slow here"; can be empty

// A user name for signing in, made from the name people see: "Nova Ray" -> "novaray".
// `again`: how many times that name was taken already.
std::string username_from(const std::string& display_name, int again = 0);

}  // namespace gl
