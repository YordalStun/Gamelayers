#pragma once
// Minimal test harness: no dependencies, runs the same on Linux and Windows.
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace gltest {
struct Case { const char* name; std::function<void()> fn; };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
struct Reg { Reg(const char* n, std::function<void()> f) { cases().push_back({n, std::move(f)}); } };
inline void fail(const char* file, int line, const std::string& what) {
  std::printf("    FAIL %s:%d: %s\n", file, line, what.c_str());
  ++failures();
}
template <typename A, typename B>
std::string show(const A& a, const B& b) { std::ostringstream s; s << a << " != " << b; return s.str(); }
}  // namespace gltest

#define GL_CAT2(a, b) a##b
#define GL_CAT(a, b) GL_CAT2(a, b)
#define TEST(name) \
  static void GL_CAT(test_fn_, __LINE__)(); \
  static gltest::Reg GL_CAT(test_reg_, __LINE__)(name, GL_CAT(test_fn_, __LINE__)); \
  static void GL_CAT(test_fn_, __LINE__)()
#define CHECK(c) do { if (!(c)) gltest::fail(__FILE__, __LINE__, #c); } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (!(_a == _b)) gltest::fail(__FILE__, __LINE__, std::string(#a " == " #b ": ") + gltest::show(_a, _b)); } while (0)
