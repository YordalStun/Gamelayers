#include "proc.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include "sysinfo.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace gl::server {

#ifdef _WIN32
struct Proc::Handles {
  HANDLE process = nullptr, job = nullptr, out = nullptr, err = nullptr;
  ~Handles() {
    for (HANDLE x : {process, job, out, err}) if (x) CloseHandle(x);
  }
};
namespace {
// One argument quoted the way Windows programs split their command line.
void append_arg(std::wstring& line, const std::wstring& a) {
  if (!line.empty()) line += L' ';
  if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) { line += a; return; }
  line += L'"';
  size_t slashes = 0;
  for (wchar_t c : a) {
    if (c == L'\\') { ++slashes; continue; }
    line.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    line += c;
  }
  line.append(slashes * 2, L'\\');
  line += L'"';
}
}  // namespace

std::unique_ptr<Proc> Proc::start(const std::vector<std::string>& args, std::function<void(const std::string&)> on_line, std::string* err) {
  static std::mutex spawn;  // so one program's pipes aren't inherited by another
  std::lock_guard lk(spawn);
  auto p = std::unique_ptr<Proc>(new Proc);
  p->h_ = std::make_unique<Handles>();
  p->on_line_ = std::move(on_line);
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
  HANDLE ow = nullptr, ew = nullptr;
  auto fail = [&](const char* what) {
    if (err) *err = std::string(what) + " (" + std::to_string(GetLastError()) + ")";
    if (ow) CloseHandle(ow);
    if (ew) CloseHandle(ew);
    return std::unique_ptr<Proc>{};
  };
  if (!CreatePipe(&p->h_->out, &ow, &sa, 0) || !CreatePipe(&p->h_->err, &ew, &sa, 0)) return fail("no pipe");
  SetHandleInformation(p->h_->out, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(p->h_->err, HANDLE_FLAG_INHERIT, 0);
  HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  std::wstring line;
  for (auto& a : args) append_arg(line, widen(a));
  STARTUPINFOW si{};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = nul;
  si.hStdOutput = ow;
  si.hStdError = ew;
  PROCESS_INFORMATION pi{};
  const BOOL ok = CreateProcessW(widen(args[0]).c_str(), line.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW | CREATE_SUSPENDED | IDLE_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);
  if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
  if (!ok) return fail("couldn't start it");
  CloseHandle(ow);
  CloseHandle(ew);
  p->h_->process = pi.hProcess;
  // If the server stops for any reason, Windows ends the helper too.
  p->h_->job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
  li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(p->h_->job, JobObjectExtendedLimitInformation, &li, sizeof li);
  AssignProcessToJobObject(p->h_->job, pi.hProcess);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  p->out_thread_ = std::thread([q = p.get()] { q->read_pipe(false); });
  p->err_thread_ = std::thread([q = p.get()] { q->read_pipe(true); });
  return p;
}

static bool read_some(HANDLE h, char* buf, size_t n, size_t& got) {
  DWORD g = 0;
  const BOOL ok = ReadFile(h, buf, static_cast<DWORD>(n), &g, nullptr);
  got = g;
  return ok && g;
}

bool Proc::wait(int ms) {
  if (ended_) return true;
  if (WaitForSingleObject(h_->process, static_cast<DWORD>(ms)) != WAIT_OBJECT_0) return false;
  DWORD c = 1;
  GetExitCodeProcess(h_->process, &c);
  code_ = static_cast<int>(c);
  ended_ = true;
  return true;
}
void Proc::pause(bool on) {
  if (ended_ || on == paused_) return;
  using Fn = LONG(NTAPI*)(HANDLE);
  static const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
  static const Fn suspend = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(nt, "NtSuspendProcess")));
  static const Fn resume = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(nt, "NtResumeProcess")));
  if (suspend && resume) (on ? suspend : resume)(h_->process);
  paused_ = on;
}
void Proc::kill() {
  if (!ended_) TerminateProcess(h_->process, 1);
}
#else
struct Proc::Handles {
  pid_t pid = -1;
  int out = -1, err = -1;
  ~Handles() {
    if (out >= 0) close(out);
    if (err >= 0) close(err);
  }
};

std::unique_ptr<Proc> Proc::start(const std::vector<std::string>& args, std::function<void(const std::string&)> on_line, std::string* err) {
  auto p = std::unique_ptr<Proc>(new Proc);
  p->h_ = std::make_unique<Handles>();
  p->on_line_ = std::move(on_line);
  int o[2], e[2];
  if (pipe2(o, O_CLOEXEC) != 0) { if (err) *err = std::strerror(errno); return nullptr; }
  if (pipe2(e, O_CLOEXEC) != 0) { if (err) *err = std::strerror(errno); close(o[0]); close(o[1]); return nullptr; }
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  const int nul = open("/dev/null", O_RDONLY | O_CLOEXEC);
  const pid_t pid = fork();
  if (pid == 0) {
    // Only calls that are safe between fork and exec.
    dup2(nul, 0);
    dup2(o[1], 1);
    dup2(e[1], 2);
    setpgid(0, 0);  // Ctrl+C on the server's console must not cut it off half-way
    setpriority(PRIO_PROCESS, 0, 19);
    execv(argv[0], argv.data());
    _exit(127);
  }
  close(o[1]);
  close(e[1]);
  if (nul >= 0) close(nul);
  p->h_->out = o[0];
  p->h_->err = e[0];
  if (pid < 0) { if (err) *err = std::strerror(errno); p->ended_ = true; return nullptr; }
  p->h_->pid = pid;
  p->out_thread_ = std::thread([q = p.get()] { q->read_pipe(false); });
  p->err_thread_ = std::thread([q = p.get()] { q->read_pipe(true); });
  return p;
}

static bool read_some(int fd, char* buf, size_t n, size_t& got) {
  ssize_t r;
  do r = read(fd, buf, n);
  while (r < 0 && errno == EINTR);
  got = r > 0 ? static_cast<size_t>(r) : 0;
  return r > 0;
}

bool Proc::wait(int ms) {
  if (ended_) return true;
  const int64_t until = steady_ms() + ms;
  for (;;) {
    int st = 0;
    const pid_t r = waitpid(h_->pid, &st, WNOHANG);
    if (r == h_->pid || (r < 0 && errno == ECHILD)) {
      code_ = r > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : 1;
      ended_ = true;
      return true;
    }
    if (steady_ms() >= until) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}
void Proc::pause(bool on) {
  if (ended_ || on == paused_) return;
  ::kill(h_->pid, on ? SIGSTOP : SIGCONT);
  paused_ = on;
}
void Proc::kill() {
  if (!ended_) ::kill(h_->pid, SIGKILL);
}
#endif

void Proc::read_pipe(bool err_pipe) {
  char buf[4096];
  size_t got = 0;
  std::string line;
  while (read_some(err_pipe ? h_->err : h_->out, buf, sizeof buf, got)) {
    if (err_pipe) {
      std::lock_guard lk(mu_);
      err_tail_.append(buf, got);
      if (err_tail_.size() > 8192) err_tail_.erase(0, err_tail_.size() - 4096);
      continue;
    }
    line.append(buf, got);
    size_t nl;
    while ((nl = line.find('\n')) != std::string::npos) {
      std::string one = line.substr(0, nl);
      if (!one.empty() && one.back() == '\r') one.pop_back();
      if (on_line_) on_line_(one);
      line.erase(0, nl + 1);
    }
  }
  if (!line.empty() && on_line_) on_line_(line);
}

Proc::~Proc() {
  if (!ended_ && h_) {
    pause(false);
    kill();
    wait(5000);
  }
  if (out_thread_.joinable()) out_thread_.join();
  if (err_thread_.joinable()) err_thread_.join();
}

std::string Proc::errors() {
  if (ended_ && err_thread_.joinable()) err_thread_.join();  // the last words may still be on their way
  std::lock_guard lk(mu_);
  return trim(err_tail_);
}

RunResult run_program(const std::vector<std::string>& args, int timeout_ms) {
  RunResult r;
  {
    std::string out;
    auto p = Proc::start(args, [&out](const std::string& l) { out += l; out += '\n'; }, &r.err);
    if (!p) return r;
    if (!p->wait(timeout_ms)) { r.err = "took too long"; return r; }
    r.code = p->exit_code();
    r.err = p->errors();
    p.reset();  // the reader threads are done with `out`
    r.out = std::move(out);
  }
  return r;
}

fs::path find_program(const std::string& name) {
#ifdef _WIN32
  const std::string file = name + ".exe";
  const char sep = ';';
#else
  const std::string file = name;
  const char sep = ':';
#endif
  std::error_code ec;
  if (auto p = program_dir() / file; fs::is_regular_file(p, ec)) return p;
  const char* path = std::getenv("PATH");
  std::string s = path ? path : "";
  for (size_t a = 0; a <= s.size();) {
    size_t b = std::min(s.find(sep, a), s.size());
    if (b > a)
      if (auto p = fs::path(s.substr(a, b - a)) / file; fs::is_regular_file(p, ec)) return p;
    a = b + 1;
  }
  return {};
}

}  // namespace gl::server
