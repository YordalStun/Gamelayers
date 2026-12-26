#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#endif
#include <chrono>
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
    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto at = reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress);
    std::printf("CRASH in %s: exception 0x%08lX at %p (image offset 0x%llx; addr2line -e gl_tests.exe 0x%llx)\n", g_current,
                e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, (unsigned long long)(at - base),
                (unsigned long long)(0x140000000ull + (at - base)));
    std::fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
  });
#endif
  gl::Log::set_level(gl::LogLevel::Warn);
  std::printf("Lobby Tapes tests, %s\n", gl::version_full().c_str());
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0;
  for (auto& c : gltest::cases()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    int before = gltest::failures();
    g_current = c.name;
    const auto from = std::chrono::steady_clock::now();
    std::printf("  ..   %s\r", c.name);
    try {
      c.fn();
    } catch (const std::exception& e) {
      gltest::fail(__FILE__, __LINE__, std::string("exception: ") + e.what());
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    std::printf("%s %s", gltest::failures() == before ? "  ok  " : "  FAIL", c.name);
    if (took > 1) std::printf("  (%.1f s)", took);
    std::printf("\n");
    ++run;
  }
  std::printf("%d tests, %d failures\n", run, gltest::failures());
  return gltest::failures() == 0 ? 0 : 1;
}
