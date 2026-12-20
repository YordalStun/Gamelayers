#pragma once
#include <format>
#include <string>
#include <string_view>
#include "gl/util.h"

namespace gl {

enum class LogLevel { Debug, Info, Warn, Error };

// Thread-safe rotating file log. Without init() it writes to stderr only.
class Log {
 public:
  static void init(const fs::path& dir, const std::string& base_name,
                   uint64_t max_bytes = 5ull << 20, int keep_files = 5);
  static void set_level(LogLevel l);
  static void write(LogLevel l, std::string_view msg);
  static fs::path current_file();
  static void shutdown();
};

template <typename... A>
void log_info(std::format_string<A...> f, A&&... a) { Log::write(LogLevel::Info, std::format(f, std::forward<A>(a)...)); }
template <typename... A>
void log_warn(std::format_string<A...> f, A&&... a) { Log::write(LogLevel::Warn, std::format(f, std::forward<A>(a)...)); }
template <typename... A>
void log_error(std::format_string<A...> f, A&&... a) { Log::write(LogLevel::Error, std::format(f, std::forward<A>(a)...)); }
template <typename... A>
void log_debug(std::format_string<A...> f, A&&... a) { Log::write(LogLevel::Debug, std::format(f, std::forward<A>(a)...)); }

}  // namespace gl
