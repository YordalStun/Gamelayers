#pragma once
#include <string_view>

#include <nlohmann/json.hpp>

namespace gl {

// Parse text that should hold a JSON object. Anything else (missing file,
// bad JSON, null, an array) gives an empty object, so .value() never throws.
inline nlohmann::json parse_object(std::string_view text) {
  auto j = nlohmann::json::parse(text, nullptr, false);
  return j.is_object() ? j : nlohmann::json::object();
}

}  // namespace gl
