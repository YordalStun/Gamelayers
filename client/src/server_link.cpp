#include "server_link.h"
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <format>
#include <fstream>
#include <optional>
#include <nlohmann/json.hpp>
#include "gl/json_safe.h"
#include "gl/log.h"
#include "gl/util.h"
#include "gl/version.h"
#include "http.h"
#include "paths.h"

namespace gl {
namespace {
using json = nlohmann::json;

fs::path state_file() { return paths::app_data() / L"server.json"; }

std::string b64(const std::string& in) {
  DWORD n = 0;
  CryptBinaryToStringA((const BYTE*)in.data(), (DWORD)in.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &n);
  std::string out(n, '\0');
  CryptBinaryToStringA((const BYTE*)in.data(), (DWORD)in.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &n);
  out.resize(n);
  return out;
}
std::string unb64(const std::string& in) {
  DWORD n = 0;
  CryptStringToBinaryA(in.c_str(), (DWORD)in.size(), CRYPT_STRING_BASE64_ANY, nullptr, &n, nullptr, nullptr);
  std::string out(n, '\0');
  CryptStringToBinaryA(in.c_str(), (DWORD)in.size(), CRYPT_STRING_BASE64_ANY, (BYTE*)out.data(), &n, nullptr, nullptr);
  out.resize(n);
  return out;
}
// The certificate password is kept encrypted to this Windows account (DPAPI).
std::string protect(const std::string& s) {
  DATA_BLOB in{(DWORD)s.size(), (BYTE*)s.data()}, out{};
  if (!CryptProtectData(&in, L"Game Layers", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
  std::string r((char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return b64(r);
}
std::string unprotect(const std::string& s) {
  std::string raw = unb64(s);
  DATA_BLOB in{(DWORD)raw.size(), (BYTE*)raw.data()}, out{};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
  std::string r((char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return r;
}

struct Url { std::wstring host; int port = 443; };
std::optional<Url> parse_url(const std::string& u) {
  const std::string pre = "https://";
  if (u.rfind(pre, 0) != 0) return std::nullopt;
  std::string rest = u.substr(pre.size());
  rest = rest.substr(0, rest.find('/'));
  Url out;
  auto colon = rest.rfind(':');
  if (colon != std::string::npos) {
    out.port = std::atoi(rest.c_str() + colon + 1);
    rest = rest.substr(0, colon);
  }
  out.host = widen(rest);
  return out;
}

// The server's certificate must be signed by the CA from the setup file.
bool signed_by(PCCERT_CONTEXT server, const std::string& ca_pem) {
  std::string der;
  DWORD n = 0;
  if (!CryptStringToBinaryA(ca_pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, nullptr, &n, nullptr, nullptr)) return false;
  der.resize(n);
  CryptStringToBinaryA(ca_pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, (BYTE*)der.data(), &n, nullptr, nullptr);
  PCCERT_CONTEXT ca = CertCreateCertificateContext(X509_ASN_ENCODING, (const BYTE*)der.data(), n);
  if (!ca) return false;
  BOOL ok = CryptVerifyCertificateSignatureEx(0, X509_ASN_ENCODING, CRYPT_VERIFY_CERT_SIGN_SUBJECT_CERT, (void*)server,
                                              CRYPT_VERIFY_CERT_SIGN_ISSUER_CERT, (void*)ca, 0, nullptr);
  CertFreeCertificateContext(ca);
  return ok;
}

}  // namespace

std::string ServerState::summary() const {
  if (!configured) return "Friend server: not set up";
  if (!reachable) return "Friend server: can't reach it" + (error.empty() ? "" : " (" + error + ")");
  if (mismatch) return describe_match(compare_builds(this_build().build, server_build), this_build().build, server_build);
  return std::format("Friend server: in sync (both build {})", server_build);
}

ServerState load_server_state() {
  ServerState s;
  auto txt = read_file(state_file());
  if (!txt) return s;
  auto j = parse_object(*txt);
  s.url = j.value("server_url", "");
  s.username = j.value("username", "");
  s.setup_build = j.value("setup_build", 0);
  s.configured = !s.url.empty() && fs::exists(paths::app_data() / L"server" / L"device.p12");
  return s;
}

bool import_setup_file(const std::wstring& path, std::string* err) {
  auto txt = read_file(path);
  auto j = parse_object(txt ? *txt : "");
  if (!txt || j.is_discarded() || j.value("type", "") != "gamelayers-setup") {
    *err = "That isn't a Game Layers setup file.";
    return false;
  }
  if (!parse_url(j.value("server_url", ""))) { *err = "The setup file has no server address."; return false; }
  const fs::path dir = paths::app_data() / L"server";
  std::error_code ec;
  fs::create_directories(dir, ec);
  std::string p12 = unb64(j.value("p12_base64", ""));
  if (p12.empty()) { *err = "The setup file has no certificate."; return false; }
  json st = {{"server_url", j["server_url"]},
             {"username", j.value("username", "")},
             {"role", j.value("role", "member")},
             {"setup_build", j.value("server_build", 0)},
             {"p12_password", protect(j.value("p12_password", ""))}};
  bool ok = atomic_write(dir / L"device.p12", p12, err) && atomic_write(dir / L"ca.pem", j.value("ca_pem", ""), err) &&
            atomic_write(state_file(), st.dump(2), err);
  if (ok) log_info("imported friend server setup for {} ({})", st["username"].get<std::string>(), st["server_url"].get<std::string>());
  return ok;
}

void refresh_server_state(ServerState& s) {
  s.reachable = false;
  s.mismatch = false;
  if (!s.configured) return;
  auto txt = read_file(state_file());
  auto j = parse_object(txt ? *txt : "");
  auto p12 = read_file(paths::app_data() / L"server" / L"device.p12");
  auto ca = read_file(paths::app_data() / L"server" / L"ca.pem");
  auto url = parse_url(s.url);
  if (!p12 || !ca || !url || j.is_discarded()) { s.error = "setup files missing"; return; }

  std::wstring pw = widen(unprotect(j.value("p12_password", "")));
  CRYPT_DATA_BLOB blob{(DWORD)p12->size(), (BYTE*)p12->data()};
  HCERTSTORE store = PFXImportCertStore(&blob, pw.c_str(), CRYPT_USER_KEYSET);
  if (!store) { s.error = "certificate won't open"; return; }
  PCCERT_CONTEXT cert = nullptr;
  // The bundle holds the CA too: use the certificate that has a private key.
  while ((cert = CertEnumCertificatesInStore(store, cert))) {
    DWORD sz = 0;
    if (CertGetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &sz)) break;
  }
  if (!cert) { CertCloseStore(store, 0); s.error = "no key in certificate"; return; }

  HttpRequest r;
  r.host = url->host;
  r.port = url->port;
  r.path = "/api/version";
  r.client_cert = cert;
  r.ignore_cert_errors = true;  // our own CA; checked below instead
  r.verify_server = [&](const void* sc) { return signed_by(static_cast<PCCERT_CONTEXT>(sc), *ca); };
  r.timeout_ms = 5000;
  HttpResult res = http(r);
  CertFreeCertificateContext(cert);
  CertCloseStore(store, 0);
  if (res.status != 200) {
    s.error = res.status ? "HTTP " + std::to_string(res.status) : res.error;
    return;
  }
  auto b = json::parse(res.body, nullptr, false);
  auto bi = b.is_discarded() ? std::nullopt : build_from_json(b);
  if (!bi) { s.error = "unexpected reply"; return; }
  s.reachable = true;
  s.error.clear();
  s.server_build = bi->build;
  s.mismatch = compare_builds(this_build().build, bi->build) != BuildMatch::Same;
  log_info("friend server build {} ({})", bi->build, s.mismatch ? "different" : "in sync");
}

}  // namespace gl

namespace gl {
namespace {
// A stable id for this PC, so the server can tie a setup file to one machine.
std::string machine_id() {
  wchar_t buf[128] = {};
  DWORD sz = sizeof buf;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY,
                   nullptr, buf, &sz) != ERROR_SUCCESS)
    return "unknown";
  return narrow(buf);
}
}  // namespace

ServerApi::~ServerApi() {
  if (cert_) CertFreeCertificateContext(static_cast<PCCERT_CONTEXT>(cert_));
  if (store_) CertCloseStore(static_cast<HCERTSTORE>(store_), 0);
}

bool ServerApi::open(std::string* err) {
  auto txt = read_file(state_file());
  auto j = parse_object(txt ? *txt : "");
  auto p12 = read_file(paths::app_data() / L"server" / L"device.p12");
  auto ca = read_file(paths::app_data() / L"server" / L"ca.pem");
  auto url = parse_url(j.value("server_url", ""));
  if (!txt || !p12 || !ca || !url) { if (err) *err = "not set up"; return false; }
  std::wstring pw = widen(unprotect(j.value("p12_password", "")));
  CRYPT_DATA_BLOB blob{(DWORD)p12->size(), (BYTE*)p12->data()};
  HCERTSTORE store = PFXImportCertStore(&blob, pw.c_str(), CRYPT_USER_KEYSET);
  if (!store) { if (err) *err = "certificate won't open"; return false; }
  PCCERT_CONTEXT cert = nullptr;
  while ((cert = CertEnumCertificatesInStore(store, cert))) {
    DWORD sz = 0;
    if (CertGetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &sz)) break;
  }
  if (!cert) { CertCloseStore(store, 0); if (err) *err = "no key in certificate"; return false; }
  store_ = store;
  cert_ = cert;
  host_ = url->host;
  port_ = url->port;
  ca_pem_ = *ca;
  user_ = j.value("username", "");
  password_ = unprotect(j.value("password", ""));
  machine_id_ = machine_id();
  return true;
}

ServerApi::Reply ServerApi::raw(const std::string& method, const std::string& path, const std::string& body,
                                const std::string& ct, int timeout_ms) {
  HttpRequest r;
  r.method = method;
  r.host = host_;
  r.port = port_;
  r.path = path;
  r.body = body;
  r.content_type = ct;
  r.bearer = token_;
  r.client_cert = cert_;
  r.ignore_cert_errors = true;
  const std::string& ca = ca_pem_;
  r.verify_server = [&ca](const void* sc) { return signed_by(static_cast<PCCERT_CONTEXT>(sc), ca); };
  r.timeout_ms = timeout_ms;
  HttpResult h = http(r);
  return {h.status, h.body, h.status ? std::string() : h.error};
}

bool ServerApi::download(const std::string& path, const fs::path& file, const std::function<bool()>& cancel,
                         const std::function<void(uint64_t, uint64_t)>& progress, std::string* err) {
  const fs::path part = fs::path(file.wstring() + L".part");
  for (int attempt = 0; attempt < 2; ++attempt) {
    std::error_code ec;
    uint64_t have = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
    // How big is it? (HEAD isn't routed; the upload record has the size.)
    HttpRequest r;
    r.method = "GET";
    r.host = host_;
    r.port = port_;
    r.path = path;
    r.bearer = token_;
    r.client_cert = cert_;
    r.ignore_cert_errors = true;
    const std::string& ca = ca_pem_;
    r.verify_server = [&ca](const void* sc) { return signed_by(static_cast<PCCERT_CONTEXT>(sc), ca); };
    r.timeout_ms = 120'000;
    if (have) r.range = "bytes=" + std::to_string(have) + "-";
    std::ofstream out;
    bool opened = false;
    uint64_t done = have;
    r.sink = [&](const char* p, size_t n) {
      if (!opened) {
        out.open(part, std::ios::binary | (have ? std::ios::app : std::ios::trunc));
        opened = true;
      }
      out.write(p, (std::streamsize)n);
      done += n;
      if (progress) progress(done, 0);
      return !(cancel && cancel()) && out.good();
    };
    HttpResult h = http(r);
    out.close();
    if (h.status == 401 && attempt == 0 && login(user_, password_, nullptr, nullptr)) continue;
    if (h.status == 200 && have) {
      // The server ignored the range and sent it all: what we wrote was appended. Start again cleanly.
      fs::remove(part, ec);
      if (attempt == 0) continue;
    }
    if (h.status == 416) { fs::remove(part, ec); continue; }
    if (h.status != 200 && h.status != 206) {
      if (err) *err = h.status ? reply_error({h.status, h.body, h.error}) : h.error;
      return false;
    }
    if (!h.error.empty()) { if (err) *err = h.error; return false; }  // stopped part-way: resume next time
    fs::remove(file, ec);
    fs::rename(part, file, ec);
    if (ec) { if (err) *err = ec.message(); return false; }
    return true;
  }
  if (err) *err = "download failed";
  return false;
}

std::string reply_error(const ServerApi::Reply& r) {
  if (!r.status) return r.error.empty() ? "can't reach the server" : r.error;
  auto j = json::parse(r.body, nullptr, false);
  if (!j.is_discarded() && j.is_object() && j.contains("error") && j["error"].is_string()) return j["error"];
  return "server said " + std::to_string(r.status);
}

bool ServerApi::login(const std::string& user, const std::string& password, bool* must_change, std::string* err) {
  json b = {{"username", user}, {"password", password}, {"machine_id", machine_id_}, {"client_build", this_build().build}};
  auto r = raw("POST", "/api/login", b.dump(), "application/json", 15000);
  if (r.status != 200) { if (err) *err = reply_error(r); return false; }
  auto j = parse_object(r.body);
  if (!j.contains("token")) { if (err) *err = "unexpected reply"; return false; }
  token_ = j.value("token", "");
  if (must_change) *must_change = j.value("must_change_password", false);
  user_ = user;
  password_ = password;
  // Save the sign-in (encrypted) so it renews by itself.
  auto txt = read_file(state_file());
  auto st = parse_object(txt ? *txt : "");
  st["username"] = user;
  st["password"] = protect(password);
  atomic_write(state_file(), st.dump(2));
  log_info("signed in to the friend server as {}", user);
  return true;
}

bool ServerApi::change_password(const std::string& old_pw, const std::string& new_pw, std::string* err) {
  json b = {{"old_password", old_pw}, {"new_password", new_pw}};
  auto r = call("POST", "/api/password", b.dump());
  if (r.status != 200) { if (err) *err = reply_error(r); return false; }
  return login(user_, new_pw, nullptr, err);
}

void ServerApi::forget_credentials() {
  password_.clear();
  token_.clear();
  auto txt = read_file(state_file());
  auto st = parse_object(txt ? *txt : "");
  if (!st.empty()) {
    st.erase("password");
    atomic_write(state_file(), st.dump(2));
  }
}

ServerApi::Reply ServerApi::call(const std::string& method, const std::string& path, const std::string& body,
                                 const std::string& ct, int timeout_ms) {
  if (token_.empty() && !password_.empty()) login(user_, password_, nullptr, nullptr);
  auto r = raw(method, path, body, ct, timeout_ms);
  if (r.status == 401 && !password_.empty()) {
    std::string err;
    if (login(user_, password_, nullptr, &err)) r = raw(method, path, body, ct, timeout_ms);
    else if (err.find("password") != std::string::npos) forget_credentials();  // changed elsewhere: ask again
  }
  return r;
}

}  // namespace gl
