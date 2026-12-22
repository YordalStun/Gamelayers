#pragma once
#include <windows.h>
#include <optional>
#include <string>
#include <vector>

namespace gl::ui {
struct Field {
  std::wstring label;
  std::wstring value;
  bool password = false;
};
// Small modal form (sign-in, new password). Returns the values, or nothing if cancelled.
std::optional<std::vector<std::wstring>> prompt(HWND owner, const std::wstring& title, const std::wstring& message,
                                                std::vector<Field> fields, const std::wstring& ok_text = L"OK");
}
