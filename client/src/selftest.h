#pragma once
#include <string>
namespace gl {
int run_selftest();
int run_server_test(const std::string& setup_line);
int run_setup_file_test(const std::wstring& setup_file, const std::string& temp_password);
}
