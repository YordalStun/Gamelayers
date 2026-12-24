#include "server_link.h"
#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <winhttp.h>
#include <format>
#include <fstream>
#include <mutex>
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
  if (!CryptProtectData(&in, L"Lobby Tapes", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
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
  auto a = parse_address(rest);
  if (!a) return std::nullopt;
  Url out;
  // An address without a port in a setup file means the usual https port.
  const bool has_port = rest.find(':', rest.find(']') == std::string::npos ? 0 : rest.find(']')) != std::string::npos;
  out.port = has_port ? a->port : 443;
  out.host = widen(a->host.find(':') != std::string::npos ? "[" + a->host + "]" : a->host);
  return out;
}

std::string pem_to_der(const std::string& pem) {
  DWORD n = 0;
  if (!CryptStringToBinaryA(pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, nullptr, &n, nullptr, nullptr)) return {};
  std::string der(n, '\0');
  if (!CryptStringToBinaryA(pem.c_str(), 0, CRYPT_STRING_BASE64HEADER, (BYTE*)der.data(), &n, nullptr, nullptr)) return {};
  der.resize(n);
  return der;
}

}  // namespace

std::string sha256_hex(const std::string& data) {
  BYTE h[32];
  DWORD n = sizeof h;
  if (!CryptHashCertificate2(L"SHA256", 0, nullptr, (const BYTE*)data.data(), (DWORD)data.size(), h, &n) || n != 32) return {};
  std::string out;
  for (BYTE b : h) out += std::format("{:02x}", b);
  return out;
}

namespace {

// Friends' own certificates come from the same authority: only one made for a server counts as the server.
bool made_for_a_server(PCCERT_CONTEXT c) {
  DWORD n = 0;
  if (!CertGetEnhancedKeyUsage(c, 0, nullptr, &n) || !n) return false;
  std::string buf(n, '\0');
  auto* u = reinterpret_cast<CERT_ENHKEY_USAGE*>(buf.data());
  if (!CertGetEnhancedKeyUsage(c, 0, u, &n)) return false;
  for (DWORD i = 0; i < u->cUsageIdentifier; ++i)
    if (std::string_view(u->rgpszUsageIdentifier[i]) == szOID_PKIX_KP_SERVER_AUTH) return true;
  return false;
}

// The server's certificate must be signed by the CA from the setup file.
bool signed_by(PCCERT_CONTEXT server, const std::string& ca_pem) {
  const std::string der = pem_to_der(ca_pem);
  if (der.empty() || !made_for_a_server(server)) return false;
  PCCERT_CONTEXT ca = CertCreateCertificateContext(X509_ASN_ENCODING, (const BYTE*)der.data(), (DWORD)der.size());
  if (!ca) return false;
  BOOL ok = CryptVerifyCertificateSignatureEx(0, X509_ASN_ENCODING, CRYPT_VERIFY_CERT_SIGN_SUBJECT_CERT, (void*)server,
                                              CRYPT_VERIFY_CERT_SIGN_ISSUER_CERT, (void*)ca, 0, nullptr);
  CertFreeCertificateContext(ca);
  return ok;
}

fs::path server_dir() { return paths::app_data() / L"server"; }

// The session every ServerApi shares.
std::mutex g_session_mu;
std::string g_token, g_token_user;
std::shared_ptr<DeviceCert> g_cert;
std::string g_cert_from;  // hash of the bundle it came from

}  // namespace

struct DeviceCert {
  HCERTSTORE store = nullptr;
  PCCERT_CONTEXT cert = nullptr;
  ~DeviceCert() {
    if (cert) {
      // Opening the bundle put a copy of its key in this account's key store (TLS in Windows
      // needs it there): take it out again.
      DWORD n = 0;
      if (CertGetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &n)) {
        std::string buf(n, '\0');
        auto* info = reinterpret_cast<CRYPT_KEY_PROV_INFO*>(buf.data());
        if (CertGetCertificateContextProperty(cert, CERT_KEY_PROV_INFO_PROP_ID, info, &n)) {
          if (info->dwProvType) {
            HCRYPTPROV p = 0;
            CryptAcquireContextW(&p, info->pwszContainerName, info->pwszProvName, info->dwProvType, CRYPT_DELETEKEYSET | (info->dwFlags & CRYPT_MACHINE_KEYSET));
          } else {
            HCRYPTPROV_OR_NCRYPT_KEY_HANDLE k = 0;
            DWORD spec = 0;
            BOOL free_it = FALSE;
            if (CryptAcquireCertificatePrivateKey(cert, CRYPT_ACQUIRE_ONLY_NCRYPT_KEY_FLAG | CRYPT_ACQUIRE_SILENT_FLAG, nullptr, &k, &spec, &free_it))
              NCryptDeleteKey(k, 0);  // frees the handle too
          }
        }
      }
      CertFreeCertificateContext(cert);
    }
    if (store) CertCloseStore(store, 0);
  }
};

namespace {
std::shared_ptr<DeviceCert> device_cert(const json& state, std::string* err) {
  auto p12 = read_file(server_dir() / L"device.p12");
  if (!p12) { if (err) *err = "not set up"; return nullptr; }
  const std::string from = sha256_hex(*p12);
  std::lock_guard lk(g_session_mu);
  if (g_cert && g_cert_from == from) return g_cert;
  auto d = std::make_shared<DeviceCert>();
  std::wstring pw = widen(unprotect(state.value("p12_password", "")));
  CRYPT_DATA_BLOB blob{(DWORD)p12->size(), (BYTE*)p12->data()};
  d->store = PFXImportCertStore(&blob, pw.c_str(), CRYPT_USER_KEYSET);
  SecureZeroMemory(pw.data(), pw.size() * sizeof(wchar_t));
  if (!d->store) { if (err) *err = "this PC's certificate won't open. Connect again with a new-PC code"; return nullptr; }
  // The bundle holds the CA too: use the certificate that has a private key.
  PCCERT_CONTEXT c = nullptr;
  while ((c = CertEnumCertificatesInStore(d->store, c))) {
    DWORD sz = 0;
    if (CertGetCertificateContextProperty(c, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &sz)) break;
  }
  if (!c) { if (err) *err = "this PC's certificate has no key. Connect again with a new-PC code"; return nullptr; }
  d->cert = c;
  g_cert = d;
  g_cert_from = from;
  return d;
}

// Keeps a setup file's contents: from a file, or straight from the server after joining.
bool store_setup(const json& j, const std::string& url, std::string* err) {
  const fs::path dir = server_dir();
  std::error_code ec;
  fs::create_directories(dir, ec);
  const std::string p12 = unb64(j.value("p12_base64", ""));
  if (p12.empty()) { *err = "The setup file has no certificate."; return false; }
  json st = {{"server_url", url},
             {"username", j.value("username", "")},
             {"role", j.value("role", "member")},
             {"setup_build", j.value("server_build", 0)},
             {"p12_password", protect(j.value("p12_password", ""))}};
  const bool ok = atomic_write(dir / L"device.p12", p12, err) && atomic_write(dir / L"ca.pem", j.value("ca_pem", ""), err) &&
                  atomic_write(state_file(), st.dump(2), err);
  std::lock_guard lk(g_session_mu);
  g_token.clear();
  return ok;
}
}  // namespace

std::string ServerState::summary() const {
  if (!configured) return "Crew Clips: not set up";
  if (!reachable) return "Crew Clips: can't reach it" + (error.empty() ? "" : " (" + error + ")");
  if (mismatch) return describe_match(compare_builds(this_build().build, server_build), this_build().build, server_build);
  return std::format("Crew Clips: in sync (both build {})", server_build);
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
    *err = "That isn't a Lobby Tapes setup file.";
    return false;
  }
  if (!parse_url(j.value("server_url", ""))) { *err = "The setup file has no server address."; return false; }
  if (!store_setup(j, j["server_url"], err)) return false;
  log_info("imported a Crew Clips setup file");
  return true;
}

void leave_server() {
  {
    ServerApi api;
    if (api.open(nullptr)) api.forget_credentials();
  }
  std::error_code ec;
  for (auto f : {L"device.p12", L"ca.pem"}) fs::remove(server_dir() / f, ec);
  fs::remove(state_file(), ec);
  std::lock_guard lk(g_session_mu);
  g_token.clear();
  g_cert.reset();
  g_cert_from.clear();
  log_info("left Crew Clips on this PC");
}

void refresh_server_state(ServerState& s) {
  s.reachable = false;
  s.mismatch = false;
  if (!s.configured) return;
  ServerApi api;
  if (!api.open(&s.error)) return;
  const auto res = api.call("GET", "/api/version", {}, "application/json", 5000);
  if (res.status != 200) {
    s.error = reply_error(res);
    return;
  }
  auto b = json::parse(res.body, nullptr, false);
  auto bi = b.is_discarded() ? std::nullopt : build_from_json(b);
  if (!bi) { s.error = "unexpected reply"; return; }
  s.reachable = true;
  s.error.clear();
  s.server_build = bi->build;
  s.mismatch = compare_builds(this_build().build, bi->build) != BuildMatch::Same;
  log_info("Crew Clips build {} ({})", bi->build, s.mismatch ? "different" : "in sync");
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

bool ServerApi::open(std::string* err) {
  auto txt = read_file(state_file());
  auto j = parse_object(txt ? *txt : "");
  auto ca = read_file(server_dir() / L"ca.pem");
  auto url = parse_url(j.value("server_url", ""));
  if (!txt || !ca || !url) { if (err) *err = "not set up"; return false; }
  cert_ = device_cert(j, err);
  if (!cert_) return false;
  host_ = url->host;
  port_ = url->port;
  if (const auto r = lan_route()) go_to(*r);
  ca_pem_ = *ca;
  user_ = j.value("username", "");
  password_ = unprotect(j.value("password", ""));
  machine_id_ = machine_id();
  return true;
}

void ServerApi::go_to(const LanRoute& r) {
  host_ = widen(r.host);
  port_ = r.port;
}
std::string ServerApi::crew_tag() const { return authority_tag(sha256_hex(pem_to_der(ca_pem_))); }
std::string ServerApi::host() const {
  std::string h = narrow(host_);
  if (h.size() > 2 && h.front() == '[') h = h.substr(1, h.size() - 2);
  return h;
}

bool ServerApi::nearby() const { return is_private_host(host()); }

std::string ServerApi::token() const {
  std::lock_guard lk(g_session_mu);
  return g_token_user == user_ ? g_token : std::string();
}

ServerApi::Reply ServerApi::raw(const std::string& method, const std::string& path, const std::string& body,
                                const std::string& ct, int timeout_ms, const std::function<bool(size_t)>& on_sent) {
  HttpRequest r;
  r.method = method;
  r.host = host_;
  r.port = port_;
  r.path = path;
  r.body = body;
  r.content_type = ct;
  r.bearer = token();
  r.on_sent = on_sent;
  r.client_cert = cert_->cert;
  r.ignore_cert_errors = true;
  const std::string& ca = ca_pem_;
  r.verify_server = [&ca](const void* sc) { return signed_by(static_cast<PCCERT_CONTEXT>(sc), ca); };
  r.timeout_ms = timeout_ms;
  HttpResult h = http(r);
  return {h.status, h.body, h.status ? std::string() : h.error};
}

bool ServerApi::download(const std::string& path, int64_t bytes, const fs::path& file, const std::function<bool()>& cancel,
                         const std::function<void(uint64_t, uint64_t)>& progress, std::string* err) {
  // The size is part of the name: if the server has made the video smaller since, an old half is no use.
  const fs::path part = fs::path(file.wstring() + L"." + std::to_wstring(bytes) + L".part");
  for (int attempt = 0; attempt < 3; ++attempt) {
    std::error_code ec;
    uint64_t have = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
    HttpRequest r;
    r.method = "GET";
    r.host = host_;
    r.port = port_;
    r.path = path + "?bytes=" + std::to_string(bytes);
    r.bearer = token();
    r.client_cert = cert_->cert;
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
      if (progress) progress(done, (uint64_t)bytes);
      return !(cancel && cancel()) && out.good();
    };
    HttpResult h = http(r);
    out.close();
    if (have && have == (uint64_t)bytes && h.status == 416) h.status = 206, h.error.clear();  // it was all here already
    if (h.status == 401 && attempt == 0 && login(user_, password_, nullptr, nullptr)) continue;
    if (h.status == 200 && have) {
      // The server ignored the range and sent it all: what we wrote was appended. Start again cleanly.
      fs::remove(part, ec);
      if (attempt == 0) continue;
    }
    if (h.status == 416) { fs::remove(part, ec); continue; }
    if (h.status != 200 && h.status != 206) {
      if (h.status == 412) fs::remove(part, ec);  // it changed: the next try starts over with the new one
      if (err) *err = h.status ? reply_error({h.status, h.body, h.error}) : h.error;
      return false;
    }
    if (!h.error.empty()) { if (err) *err = h.error; return false; }  // stopped part-way: resume next time
    if (done != (uint64_t)bytes) { if (err) *err = "the connection dropped"; return false; }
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
  {
    std::lock_guard lk(g_session_mu);
    g_token = j.value("token", "");
    g_token_user = user;
  }
  if (must_change) *must_change = j.value("must_change_password", false);
  user_ = user;
  password_ = password;
  // Save the sign-in (encrypted) so it renews by itself.
  auto txt = read_file(state_file());
  auto st = parse_object(txt ? *txt : "");
  st["username"] = user;
  st["password"] = protect(password);
  atomic_write(state_file(), st.dump(2));
  log_info("signed in to Crew Clips");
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
  {
    std::lock_guard lk(g_session_mu);
    g_token.clear();
  }
  auto txt = read_file(state_file());
  auto st = parse_object(txt ? *txt : "");
  if (!st.empty()) {
    st.erase("password");
    atomic_write(state_file(), st.dump(2));
  }
}

ServerApi::Reply ServerApi::call(const std::string& method, const std::string& path, const std::string& body,
                                 const std::string& ct, int timeout_ms, const std::function<bool(size_t)>& on_sent) {
  // One sign-in at a time: several calls starting together share the first one's session.
  static std::mutex signing_in;
  const bool open_to_all = path == "/api/version";
  auto sign_in = [&](const std::string& stale, std::string* err) {
    std::lock_guard lk(signing_in);
    if (auto t = token(); !t.empty() && t != stale) return true;  // someone else just did
    return login(user_, password_, nullptr, err);
  };
  std::string err;
  if (!open_to_all && token().empty() && !password_.empty() && !sign_in("", &err)) {
    if (err.find("wrong user name or password") != std::string::npos) forget_credentials();  // changed elsewhere: ask again
    return {0, {}, err};
  }
  const std::string used = token();
  auto r = raw(method, path, body, ct, timeout_ms, on_sent);
  if (r.status == 401 && !password_.empty()) {
    if (sign_in(used, &err)) return raw(method, path, body, ct, timeout_ms, on_sent);
    if (err.find("wrong user name or password") != std::string::npos) forget_credentials();
    return {0, {}, err};
  }
  return r;
}

// ---------------------------------------------------------------- joining

ServerApi::Reply JoinDoor::send(const std::string& method, const std::string& path, const std::string& body) {
  HttpRequest r;
  r.method = method;
  r.host = widen(near_ ? near_->host : inv_.host.find(':') != std::string::npos ? "[" + inv_.host + "]" : inv_.host);
  r.port = near_ ? near_->port : inv_.port;
  r.path = path;
  r.body = body;
  r.ignore_cert_errors = true;  // the crew's own authority; checked here instead
  r.verify_server = [this](const void* sc) { return signed_by(static_cast<PCCERT_CONTEXT>(sc), ca_pem_); };
  r.timeout_ms = 15000;
  HttpResult h = http(r);
  return {h.status, h.body, h.status ? std::string() : h.error};
}

// Is this the server the invite came from? It shows its authority; the invite has its fingerprint.
bool JoinDoor::knock(std::string* err) {
  if (!ca_pem_.empty()) return true;
  HttpRequest r;
  r.host = widen(inv_.host.find(':') != std::string::npos ? "[" + inv_.host + "]" : inv_.host);
  r.port = inv_.port;
  r.path = "/join/hello";
  r.ignore_cert_errors = true;
  PCCERT_CONTEXT shown = nullptr;
  r.verify_server = [&](const void* sc) { shown = CertDuplicateCertificateContext(static_cast<PCCERT_CONTEXT>(sc)); return shown != nullptr; };
  r.timeout_ms = 8000;
  HttpResult h = http(r);
  if (!h.status) {
    // Many routers can't reach their own outside address from inside. A server in LAN Mode answers here.
    for (auto& found : ask_lan(inv_.tag, {inv_.port, kDefaultServerPort})) {
      r.host = widen(found.host);
      r.port = found.port;
      if (shown) CertFreeCertificateContext(shown);
      shown = nullptr;
      if (const HttpResult n = http(r); n.status) { h = n; near_ = found; break; }
    }
  }
  bool ok = false;
  if (!h.status) *err = "Can't reach " + inv_.address() + ": " + h.error + ". Is the server on, and is the address right?";
  else {
    const std::string ca = parse_object(h.body).value("ca_pem", "");
    if (h.status != 200 || ca.empty()) *err = "There's something at " + inv_.address() + ", but it isn't a Lobby Tapes server (or it's an old one).";
    else if (authority_tag(sha256_hex(pem_to_der(ca))) != inv_.tag || !shown || !signed_by(shown, ca))
      *err = "The server at " + inv_.address() + " isn't the one this invite was made for. Ask for a fresh invite.";
    else { ca_pem_ = ca; ok = true; }
  }
  if (shown) CertFreeCertificateContext(shown);
  return ok;
}

namespace {
std::string sentence(std::string s) {
  if (!s.empty()) s[0] = (char)std::toupper((unsigned char)s[0]);
  if (!s.empty() && s.back() != '.') s += '.';
  return s;
}
}  // namespace

bool JoinDoor::lookup(JoinInfo* out, std::string* err) {
  if (!knock(err)) return false;
  auto r = send("POST", "/join/lookup", json{{"code", inv_.code}}.dump());
  if (r.status != 200) { *err = sentence(reply_error(r)); return false; }
  auto j = parse_object(r.body);
  auto str = [&](const char* k) { auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(); };
  out->kind = str("kind");
  out->crew = str("crew");
  out->username = str("username");
  out->name = str("name");
  out->members.clear();
  if (auto it = j.find("members"); it != j.end() && it->is_array())
    for (auto& m : *it) if (m.is_string()) out->members.push_back(m);
  if (auto it = j.find("seats_left"); it != j.end() && it->is_number_integer()) out->seats_left = it->get<int>();
  if (auto it = j.find("server"); it != j.end() && it->is_object()) if (auto b = build_from_json(*it)) out->server_build = b->build;
  return true;
}

bool JoinDoor::join(const JoinForm& f, std::string* why, std::string* err) {
  why->clear();
  if (!knock(err)) return false;
  const json b = {{"code", inv_.code}, {"username", f.username}, {"display_name", f.display_name}, {"password", f.password}, {"crew_name", f.crew_name}};
  auto r = send("POST", "/join", b.dump());
  auto j = parse_object(r.body);
  if (r.status != 201) {
    if (auto it = j.find("why"); it != j.end() && it->is_string()) *why = *it;
    *err = sentence(reply_error(r));
    return false;
  }
  if (!j.contains("setup_file") || !j["setup_file"].is_object()) { *err = "The server's answer made no sense. Is it up to date?"; return false; }
  // The address that just worked for you is the one to keep, whatever the server calls itself.
  if (!store_setup(j["setup_file"], inv_.url(), err)) return false;
  ServerApi api;
  if (!api.open(err)) return false;
  if (!api.login(j.value("username", f.username), f.password, nullptr, err)) { *err = "You're in, but signing in failed: " + *err; return false; }
  log_info("joined Crew Clips");
  return true;
}

}  // namespace gl
