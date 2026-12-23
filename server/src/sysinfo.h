#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "gl/util.h"

namespace gl::server {

// The machine the server runs on, for the admin's Overview.
struct MachineInfo {
  std::string os;
  int cores = 0;
  double cpu_pct = 0;  // since the last call
  int64_t ram_total = 0, ram_free = 0, ram_self = 0;
  int64_t disk_total = 0, disk_free = 0;  // where the data folder is
};
MachineInfo machine_info(const fs::path& data_dir);
fs::path program_dir();      // the folder this program is in
std::string lan_address();   // this machine's own IPv4 address on its network, or "127.0.0.1"

}  // namespace gl::server
