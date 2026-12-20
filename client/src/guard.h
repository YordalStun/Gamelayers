#pragma once
#include <exception>
#include <typeinfo>
#include <utility>
#include "gl/log.h"

namespace gl {

// Run f and log anything it throws instead of letting it end the program.
// Used for every thread body and window procedure: one bad reply from a
// server or a game must never close Game Layers.
inline void log_caught(const char* where) noexcept {
  try {
    throw;
  } catch (const std::exception& e) {
    log_error("{}: {} ({})", where, e.what(), typeid(e).name());
  } catch (...) {
    log_error("{}: unknown error", where);
  }
}

template <class F>
void guarded(const char* where, F&& f) noexcept {
  try { std::forward<F>(f)(); } catch (...) { log_caught(where); }
}

template <class F, class R>
R guarded(const char* where, F&& f, R fallback) noexcept {
  try { return std::forward<F>(f)(); } catch (...) { log_caught(where); }
  return fallback;
}

}  // namespace gl
