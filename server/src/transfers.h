#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <nlohmann/json.hpp>

namespace gl::server {

// What is moving right now, for the admin's Overview and so encoding can step
// aside. An upload arrives in several requests: it counts as running until
// nothing has moved for a few seconds.
class Transfers {
 public:
  enum Dir { In, Out };  // seen from the server: In = a friend sends, Out = a friend downloads
  // `n` more bytes moved. done/total describe the whole file.
  void note(Dir dir, const std::string& upload_id, const std::string& who, const std::string& what, int64_t n, int64_t done, int64_t total);
  void finished(Dir dir, const std::string& upload_id, const std::string& who);
  bool any(Dir dir) const;
  bool touching(const std::string& upload_id) const;
  nlohmann::json list() const;              // [{who, what, sending, done_bytes, bytes, bytes_per_s}]
  std::pair<int64_t, int64_t> rates() const;  // bytes/s in, out
  std::pair<int64_t, int64_t> take_totals();  // bytes since the last call (for the monthly count)

 private:
  struct T {
    std::string what;
    int64_t done = 0, total = 0, last_ms = 0;
    int64_t win_ms = 0, win_bytes = 0;  // current one-second window
    double rate = 0;
  };
  bool live(const T& t, int64_t now) const { return now - t.last_ms < 6000; }
  mutable std::mutex mu_;
  std::map<std::tuple<int, std::string, std::string>, T> t_;  // dir, upload, who
  int64_t in_ = 0, out_ = 0;
};

}  // namespace gl::server
