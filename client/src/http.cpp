#include "http.h"
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include "gl/util.h"

namespace gl {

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
  BOOL ok = WinHttpSendRequest(q, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), (DWORD)-1L,
                               (void*)r.body.data(), (DWORD)r.body.size(), (DWORD)r.body.size(), 0);
  if (!ok || !WinHttpReceiveResponse(q, nullptr)) {
    out.error = "request failed (" + std::to_string(GetLastError()) + ")";
    return done();
  }
  if (r.verify_server) {
    PCCERT_CONTEXT sc = nullptr;
    DWORD sl = sizeof sc;
    bool ok2 = WinHttpQueryOption(q, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &sc, &sl) && sc && r.verify_server(sc);
    if (sc) CertFreeCertificateContext(sc);
    if (!ok2) { out.error = "server certificate isn't from this group's server"; return done(); }
  }
  DWORD status = 0, len = sizeof status;
  WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &len, nullptr);
  out.status = (int)status;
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
