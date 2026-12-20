#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#endif
#include <cstring>
#include "testing.h"
#include "gl/log.h"
#include "gl/version.h"

static const char* g_current = "(startup)";

int main(int argc, char** argv) {
  // Print as we go: a crash must not swallow buffered output.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef _WIN32
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* e) -> LONG {
    std::printf("CRASH in %s: exception 0x%08lX at %p\n", g_current, e->ExceptionRecord->ExceptionCode,
                e->ExceptionRecord->ExceptionAddress);
    std::fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
  });
#endif
  gl::Log::set_level(gl::LogLevel::Warn);
  std::printf("Game Layers tests, %s\n", gl::version_full().c_str());
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0;
  for (auto& c : gltest::cases()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    int before = gltest::failures();
    g_current = c.name;
    std::printf("  ..   %s\r", c.name);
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
