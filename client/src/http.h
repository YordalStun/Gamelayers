#pragma once
#include <functional>
#include <string>

namespace gl {
struct HttpResult {
  int status = 0;          // 0 = couldn't connect
  std::string body;
  std::string error;
  std::string header_build;  // X-GL-Build, if the server sent one
};
struct HttpRequest {
  std::string method = "GET";
  std::wstring host;
  int port = 443;
  std::string path;
  std::string body;
  std::string content_type = "application/json";
  std::string bearer;               // Authorization: Bearer ...
  bool ignore_cert_errors = false;  // only for 127.0.0.1 (League's self-signed API)
  const void* client_cert = nullptr;  // PCCERT_CONTEXT for the Crew Clips server
  // Called with the server's PCCERT_CONTEXT before our body is sent; false aborts.
  std::function<bool(const void*)> verify_server;
  // Called as the body goes out with the bytes sent so far; false stops.
  std::function<bool(size_t)> on_sent;
  int timeout_ms = 3000;
  bool plain_http = false;  // no TLS: only for our own 127.0.0.1 listener (self-test)
  std::string range;  // "bytes=1000-" to resume a download
  std::function<void(int)> on_status;  // the reply's status, before its body: 206 carries on, 200 starts again
  // Large downloads: the body goes here instead of HttpResult::body (only for
  // 2xx replies). Return false to stop.
  std::function<bool(const char*, size_t)> sink;
};
HttpResult http(const HttpRequest& r);
}
