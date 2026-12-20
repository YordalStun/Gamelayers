#include <cstdio>
#include <cstring>
#include "testing.h"
#include "gl/log.h"
#include "gl/version.h"

int main(int argc, char** argv) {
  gl::Log::set_level(gl::LogLevel::Warn);
  std::printf("Game Layers tests, %s\n", gl::version_full().c_str());
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0;
  for (auto& c : gltest::cases()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    int before = gltest::failures();
    try {
      c.fn();
    } catch (const std::exception& e) {
      gltest::fail(__FILE__, __LINE__, std::string("exception: ") + e.what());
    }
    std::printf("%s %s\n", gltest::failures() == before ? "  ok  " : "  FAIL", c.name);
    ++run;
  }
  std::printf("%d tests, %d failures\n", run, gltest::failures());
  return gltest::failures() == 0 ? 0 : 1;
}
