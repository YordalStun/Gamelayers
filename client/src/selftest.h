#pragma once
#include <string>
namespace gl {
enum class SelftestKind {
  Everything,
  Quiet,      // from Settings, while you're using the app: no windows that open and click by themselves
  OnlyClips,  // for whoever is working on the clip editor
};
int run_selftest(SelftestKind kind);
int run_server_test(const std::string& setup_line);
int run_setup_file_test(const std::wstring& setup_file, const std::string& temp_password);
}
