#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "gl/util.h"

namespace gl::server {

// A helper program (ffmpeg, ffprobe) running beside the server at low
// priority. It can be paused and is stopped if this object goes away.
class Proc {
 public:
  // args[0] is the program's full path. on_line gets each line of its output.
  static std::unique_ptr<Proc> start(const std::vector<std::string>& args, std::function<void(const std::string&)> on_line, std::string* err);
  ~Proc();
  Proc(const Proc&) = delete;
  Proc& operator=(const Proc&) = delete;
  bool wait(int timeout_ms);  // true once it has ended
  int exit_code() const { return code_; }
  void pause(bool on);
  bool paused() const { return paused_; }
  void kill();
  std::string errors();  // the end of what it wrote to its error output

 private:
  Proc() = default;
  void read_pipe(bool err_pipe);
  struct Handles;
  std::unique_ptr<Handles> h_;
  std::function<void(const std::string&)> on_line_;
  std::thread out_thread_, err_thread_;
  std::mutex mu_;
  std::string err_tail_;
  bool paused_ = false, ended_ = false;
  int code_ = -1;
};

struct RunResult { int code = -1; std::string out, err; };
RunResult run_program(const std::vector<std::string>& args, int timeout_ms = 60'000);  // code -1: didn't start or timed out

#ifdef _WIN32
void append_arg(std::wstring& line, const std::wstring& a);  // one more argument, quoted the way Windows programs split their command line
#endif

// Finds a program next to this one, then on PATH. Empty path if it isn't there.
fs::path find_program(const std::string& name);

}  // namespace gl::server
