#pragma once
#include <atomic>
#include <functional>
#include <string>

namespace gl {

// Games that send us what happens (Valve's Game State Integration) post it to a port on this PC. Listens
// there until stop, and answers "OK" to everything. received_ms: elapsed() when the post came in.
// Only programs on this PC can reach it.
void serve_posts(int port, const char* who, const std::atomic<bool>& stop, const std::function<int64_t()>& elapsed,
                 const std::function<void(const std::string& body, int64_t received_ms)>& on_post);

}  // namespace gl
