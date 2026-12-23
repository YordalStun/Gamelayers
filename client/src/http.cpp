#include "http.h"
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <algorithm>
#include "gl/util.h"

namespace gl {

namespace {
// Why a connection failed, for people.
std::string connect_error(DWORD e) {
  switch (e) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "that address doesn't exist, or this PC is offline";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "nothing answers at that address";
    case ERROR_WINHTTP_TIMEOUT: return "it took too long to answer";
    case ERROR_WINHTTP_CONNECTION_ERROR: return "the connection dropped";
    case ERROR_WINHTTP_SECURE_FAILURE: return "the secure connection failed";
  }
  return "the connection failed (" + std::to_string(e) + ")";
}
}  // namespace

HttpResult http(const HttpRequest& r) {
  HttpResult out;
  HINTERNET s = WinHttpOpen(L"LobbyTapes", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s) { out.error = "WinHttpOpen"; return out; }
  WinHttpSetTimeouts(s, r.timeout_ms, r.timeout_ms, r.timeout_ms, r.timeout_ms);
  HINTERNET c = WinHttpConnect(s, r.host.c_str(), (INTERNET_PORT)r.port, 0);
  HINTERNET q = c ? WinHttpOpenRequest(c, widen(r.method).c_str(), widen(r.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, r.plain_http ? 0 : WINHTTP_FLAG_SECURE)
                  : nullptr;
  auto done = [&] {
    if (q) WinHttpCloseHandle(q);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return out;
  };
  if (!q) { out.error = "connect"; return done(); }
  if (r.ignore_cert_errors) {
    DWORD f = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
              SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
    WinHttpSetOption(q, WINHTTP_OPTION_SECURITY_FLAGS, &f, sizeof f);
  }
  if (r.client_cert) WinHttpSetOption(q, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, (void*)r.client_cert, sizeof(CERT_CONTEXT));
  else WinHttpSetOption(q, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0);
  std::wstring headers;
  if (!r.body.empty()) headers += L"Content-Type: " + widen(r.content_type) + L"\r\n";
  if (!r.bearer.empty()) headers += L"Authorization: Bearer " + widen(r.bearer) + L"\r\n";
  if (!r.range.empty()) headers += L"Range: " + widen(r.range) + L"\r\n";
  // Headers first: the body (a password, a video) only follows once we know who we're talking to.
  if (!WinHttpSendRequest(q, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0,
                          (DWORD)r.body.size(), 0)) {
    out.error = connect_error(GetLastError());
    return done();
  }
  if (r.verify_server) {
    PCCERT_CONTEXT sc = nullptr;
    DWORD sl = sizeof sc;
    const bool known = WinHttpQueryOption(q, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &sc, &sl) && sc && r.verify_server(sc);
    if (sc) CertFreeCertificateContext(sc);
    if (!known) { out.error = "this isn't the server your crew uses"; return done(); }
  }
  for (size_t sent = 0; sent < r.body.size();) {
    const DWORD n = (DWORD)std::min<size_t>(r.body.size() - sent, 256 * 1024);
    DWORD wrote = 0;
    if (!WinHttpWriteData(q, r.body.data() + sent, n, &wrote) || !wrote) break;  // refused part-way: the reply says why
    sent += wrote;
    if (r.on_sent && !r.on_sent(sent)) { out.error = "stopped"; return done(); }
  }
  if (!WinHttpReceiveResponse(q, nullptr)) {
    out.error = connect_error(GetLastError());
    return done();
  }
  DWORD status = 0, len = sizeof status;
  WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
  out.status = (int)status;
  if (r.on_status) r.on_status(out.status);
  wchar_t hb[64];
  DWORD hl = sizeof hb;
  if (WinHttpQueryHeaders(q, WINHTTP_QUERY_CUSTOM, L"X-GL-Build", hb, &hl, nullptr)) out.header_build = narrow(hb);
  for (;;) {
    DWORD avail = 0;
    if (!WinHttpQueryDataAvailable(q, &avail) || !avail) break;
    if (r.sink && status >= 200 && status < 300) {
      std::string buf(std::min<DWORD>(avail, 1u << 20), '\0');
      DWORD got = 0;
      if (!WinHttpReadData(q, buf.data(), (DWORD)buf.size(), &got) || !got) break;
      if (!r.sink(buf.data(), got)) { out.error = "stopped"; break; }
      continue;
    }
    size_t old = out.body.size();
    out.body.resize(old + avail);
    DWORD got = 0;
    WinHttpReadData(q, out.body.data() + old, avail, &got);
    out.body.resize(old + got);
    if (out.body.size() > (64u << 20)) break;
  }
  return done();
}

}  // namespace gl
