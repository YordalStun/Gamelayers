#include "crypto.h"
#include <cstring>
#include <ctime>
#include <format>
#include <fstream>
#include <memory>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

namespace gl::crypto {
namespace {
template <typename T, void (*F)(T*)>
struct Del { void operator()(T* p) const { F(p); } };
using PKey = std::unique_ptr<EVP_PKEY, Del<EVP_PKEY, EVP_PKEY_free>>;
using X509P = std::unique_ptr<X509, Del<X509, X509_free>>;
using BioP = std::unique_ptr<BIO, Del<BIO, BIO_free_all>>;

std::string bio_str(BIO* b) {
  char* data = nullptr;
  long n = BIO_get_mem_data(b, &data);
  return std::string(data, static_cast<size_t>(n));
}
PKey gen_key() {
  return PKey(EVP_EC_gen("P-256"));
}
std::string key_pem(EVP_PKEY* k) {
  BioP b(BIO_new(BIO_s_mem()));
  PEM_write_bio_PrivateKey(b.get(), k, nullptr, nullptr, 0, nullptr, nullptr);
  return bio_str(b.get());
}
std::string cert_pem(X509* c) {
  BioP b(BIO_new(BIO_s_mem()));
  PEM_write_bio_X509(b.get(), c);
  return bio_str(b.get());
}
PKey load_key(const std::string& pem) {
  BioP b(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())));
  return PKey(PEM_read_bio_PrivateKey(b.get(), nullptr, nullptr, nullptr));
}
X509P load_cert(const std::string& pem) {
  BioP b(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())));
  return X509P(PEM_read_bio_X509(b.get(), nullptr, nullptr, nullptr));
}
bool add_ext(X509* cert, X509* issuer, int nid, const std::string& value) {
  X509V3_CTX ctx;
  X509V3_set_ctx_nodb(&ctx);
  X509V3_set_ctx(&ctx, issuer, cert, nullptr, nullptr, 0);
  X509_EXTENSION* ex = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value.c_str());
  if (!ex) return false;
  X509_add_ext(cert, ex, -1);
  X509_EXTENSION_free(ex);
  return true;
}
X509P new_cert(EVP_PKEY* key, int days) {
  X509P c(X509_new());
  X509_set_version(c.get(), 2);
  std::string serial = random_bytes(16);
  serial[0] = static_cast<char>(serial[0] & 0x7f);
  BIGNUM* bn = BN_bin2bn(reinterpret_cast<const unsigned char*>(serial.data()), 16, nullptr);
  BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(c.get()));
  BN_free(bn);
  X509_gmtime_adj(X509_getm_notBefore(c.get()), -3600);
  X509_gmtime_adj(X509_getm_notAfter(c.get()), static_cast<long>(days) * 86400L);
  X509_set_pubkey(c.get(), key);
  return c;
}
void set_name(X509_NAME* n, const std::string& cn, const std::string& ou) {
  X509_NAME_add_entry_by_txt(n, "O", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>("Lobby Tapes"), -1, -1, 0);
  if (!ou.empty()) X509_NAME_add_entry_by_txt(n, "OU", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>(ou.c_str()), -1, -1, 0);
  X509_NAME_add_entry_by_txt(n, "CN", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>(cn.c_str()), -1, -1, 0);
}
bool is_ip(const std::string& h) {
  int a, b, c, d;
  char tail;
  return std::sscanf(h.c_str(), "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) == 4 || h.find(':') != std::string::npos;
}
}  // namespace

std::string random_bytes(size_t n) {
  std::string s(n, '\0');
  RAND_bytes(reinterpret_cast<unsigned char*>(s.data()), static_cast<int>(n));
  return s;
}
std::string hex(const std::string& bin) {
  static const char* d = "0123456789abcdef";
  std::string o;
  o.reserve(bin.size() * 2);
  for (unsigned char c : bin) { o += d[c >> 4]; o += d[c & 15]; }
  return o;
}
std::string random_token(size_t bytes) { return hex(random_bytes(bytes)); }
std::string random_code(size_t len, const char* alphabet) {
  size_t n = std::strlen(alphabet);
  std::string out;
  while (out.size() < len) {
    unsigned char c = static_cast<unsigned char>(random_bytes(1)[0]);
    if (c < 256 - (256 % n)) out += alphabet[c % n];  // no modulo bias
  }
  return out;
}
std::string sha256_file(const std::filesystem::path& file) {
  std::ifstream f(file, std::ios::binary);
  std::unique_ptr<EVP_MD_CTX, Del<EVP_MD_CTX, EVP_MD_CTX_free>> c(EVP_MD_CTX_new());
  if (!f || !c || EVP_DigestInit_ex(c.get(), EVP_sha256(), nullptr) != 1) return {};
  std::string buf(1 << 20, '\0');
  while (f) {
    f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    if (f.gcount() > 0 && EVP_DigestUpdate(c.get(), buf.data(), static_cast<size_t>(f.gcount())) != 1) return {};
  }
  if (f.bad()) return {};
  unsigned char d[EVP_MAX_MD_SIZE];
  unsigned n = 0;
  if (EVP_DigestFinal_ex(c.get(), d, &n) != 1) return {};
  return hex(std::string(reinterpret_cast<char*>(d), n));
}
bool verify_p256(const std::string& key, const std::string& text, const std::string& sig) {
  if (key.size() != 64 || sig.size() != 64) return false;
  std::string point = '\x04' + key;
  char group[] = "P-256";
  const OSSL_PARAM params[] = {OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
                               OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, point.data(), point.size()), OSSL_PARAM_construct_end()};
  std::unique_ptr<EVP_PKEY_CTX, Del<EVP_PKEY_CTX, EVP_PKEY_CTX_free>> kc(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
  EVP_PKEY* raw = nullptr;
  if (!kc || EVP_PKEY_fromdata_init(kc.get()) != 1 || EVP_PKEY_fromdata(kc.get(), &raw, EVP_PKEY_PUBLIC_KEY, const_cast<OSSL_PARAM*>(params)) != 1) return false;
  const PKey k(raw);
  std::unique_ptr<ECDSA_SIG, Del<ECDSA_SIG, ECDSA_SIG_free>> s(ECDSA_SIG_new());
  const auto* p = reinterpret_cast<const unsigned char*>(sig.data());
  BIGNUM *a = BN_bin2bn(p, 32, nullptr), *b = BN_bin2bn(p + 32, 32, nullptr);
  if (!s || !a || !b || ECDSA_SIG_set0(s.get(), a, b) != 1) { BN_free(a); BN_free(b); return false; }
  unsigned char* der = nullptr;
  const int n = i2d_ECDSA_SIG(s.get(), &der);
  std::unique_ptr<EVP_MD_CTX, Del<EVP_MD_CTX, EVP_MD_CTX_free>> c(EVP_MD_CTX_new());
  const bool ok = n > 0 && c && EVP_DigestVerifyInit(c.get(), nullptr, EVP_sha256(), nullptr, k.get()) == 1 &&
                  EVP_DigestVerify(c.get(), der, static_cast<size_t>(n), reinterpret_cast<const unsigned char*>(text.data()), text.size()) == 1;
  OPENSSL_free(der);
  return ok;
}
std::string sha256_hex(const std::string& data) {
  unsigned char md[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), md);
  return hex(std::string(reinterpret_cast<char*>(md), sizeof md));
}
std::string base64(const std::string& bin) {
  std::string out(4 * ((bin.size() + 2) / 3) + 1, '\0');
  int n = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), reinterpret_cast<const unsigned char*>(bin.data()), static_cast<int>(bin.size()));
  out.resize(static_cast<size_t>(n));
  return out;
}
std::optional<std::string> unbase64(const std::string& text) {
  std::string t;
  for (char c : text) if (c != '\n' && c != '\r' && c != ' ') t += c;
  if (t.size() % 4) return std::nullopt;
  std::string out(t.size() / 4 * 3, '\0');
  int n = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(out.data()), reinterpret_cast<const unsigned char*>(t.data()), static_cast<int>(t.size()));
  if (n < 0) return std::nullopt;
  size_t pad = (t.size() && t.back() == '=') + (t.size() > 1 && t[t.size() - 2] == '=');
  out.resize(static_cast<size_t>(n) - pad);
  return out;
}
std::string hash_password(const std::string& pw, int iterations) {
  std::string salt = random_bytes(16);
  unsigned char out[32];
  PKCS5_PBKDF2_HMAC(pw.data(), static_cast<int>(pw.size()), reinterpret_cast<const unsigned char*>(salt.data()), 16,
                    iterations, EVP_sha256(), 32, out);
  return std::format("pbkdf2-sha256${}${}${}", iterations, hex(salt), hex(std::string(reinterpret_cast<char*>(out), 32)));
}
static std::string unhex(const std::string& h) {
  std::string o;
  for (size_t i = 0; i + 1 < h.size(); i += 2) o += static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16));
  return o;
}
bool verify_password(const std::string& pw, const std::string& stored) {
  int iter = 0;
  char salt[64] = {0}, hash[128] = {0};
  if (std::sscanf(stored.c_str(), "pbkdf2-sha256$%d$%32[0-9a-f]$%64[0-9a-f]", &iter, salt, hash) != 3 || iter < 1) return false;
  std::string s = unhex(salt), expected = unhex(hash);
  unsigned char out[32];
  PKCS5_PBKDF2_HMAC(pw.data(), static_cast<int>(pw.size()), reinterpret_cast<const unsigned char*>(s.data()),
                    static_cast<int>(s.size()), iter, EVP_sha256(), 32, out);
  return expected.size() == 32 && CRYPTO_memcmp(out, expected.data(), 32) == 0;
}

std::optional<KeyCert> make_ca(const std::string& cn, int days) {
  PKey key = gen_key();
  if (!key) return std::nullopt;
  X509P c = new_cert(key.get(), days);
  set_name(X509_get_subject_name(c.get()), cn, "Certificate authority");
  X509_set_issuer_name(c.get(), X509_get_subject_name(c.get()));
  add_ext(c.get(), c.get(), NID_basic_constraints, "critical,CA:TRUE,pathlen:0");
  add_ext(c.get(), c.get(), NID_key_usage, "critical,keyCertSign,cRLSign");
  add_ext(c.get(), c.get(), NID_subject_key_identifier, "hash");
  if (!X509_sign(c.get(), key.get(), EVP_sha256())) return std::nullopt;
  return KeyCert{key_pem(key.get()), cert_pem(c.get())};
}

static std::optional<KeyCert> sign_leaf(const KeyCert& ca, const std::string& cn, const std::string& ou, int days,
                                        const std::string& eku, const std::string& san) {
  PKey cakey = load_key(ca.key_pem);
  X509P cacert = load_cert(ca.cert_pem);
  if (!cakey || !cacert) return std::nullopt;
  PKey key = gen_key();
  X509P c = new_cert(key.get(), days);
  set_name(X509_get_subject_name(c.get()), cn, ou);
  X509_set_issuer_name(c.get(), X509_get_subject_name(cacert.get()));
  add_ext(c.get(), cacert.get(), NID_basic_constraints, "critical,CA:FALSE");
  add_ext(c.get(), cacert.get(), NID_key_usage, "critical,digitalSignature,keyAgreement");
  add_ext(c.get(), cacert.get(), NID_ext_key_usage, eku);
  add_ext(c.get(), cacert.get(), NID_authority_key_identifier, "keyid");
  if (!san.empty() && !add_ext(c.get(), cacert.get(), NID_subject_alt_name, san)) return std::nullopt;
  if (!X509_sign(c.get(), cakey.get(), EVP_sha256())) return std::nullopt;
  return KeyCert{key_pem(key.get()), cert_pem(c.get())};
}

std::optional<KeyCert> make_server_cert(const KeyCert& ca, const std::vector<std::string>& hosts, int days) {
  std::string san;
  for (auto& h : hosts) {
    if (!san.empty()) san += ",";
    san += (is_ip(h) ? "IP:" : "DNS:") + h;
  }
  return sign_leaf(ca, hosts.empty() ? "localhost" : hosts[0], "Friend server", days, "serverAuth", san);
}

std::optional<KeyCert> make_client_cert(const KeyCert& ca, const std::string& user, const std::string& role, int days) {
  return sign_leaf(ca, user, role, days, "clientAuth", "");
}

std::optional<std::string> make_pkcs12(const KeyCert& kc, const std::string& ca_pem, const std::string& name,
                                       const std::string& password) {
  PKey key = load_key(kc.key_pem);
  X509P cert = load_cert(kc.cert_pem);
  X509P ca = load_cert(ca_pem);
  if (!key || !cert || !ca) return std::nullopt;
  STACK_OF(X509)* chain = sk_X509_new_null();
  sk_X509_push(chain, X509_dup(ca.get()));
  PKCS12* p12 = PKCS12_create(password.c_str(), name.c_str(), key.get(), cert.get(), chain,
                              NID_pbe_WithSHA1And3_Key_TripleDES_CBC, NID_pbe_WithSHA1And3_Key_TripleDES_CBC,
                              2048, 1, 0);
  sk_X509_pop_free(chain, X509_free);
  if (!p12) return std::nullopt;
  PKCS12_set_mac(p12, password.c_str(), -1, nullptr, 0, 2048, EVP_sha1());
  BioP b(BIO_new(BIO_s_mem()));
  i2d_PKCS12_bio(b.get(), p12);
  PKCS12_free(p12);
  return bio_str(b.get());
}

std::optional<KeyCert> open_pkcs12(const std::string& bundle, const std::string& password) {
  BioP b(BIO_new_mem_buf(bundle.data(), static_cast<int>(bundle.size())));
  PKCS12* p12 = d2i_PKCS12_bio(b.get(), nullptr);
  if (!p12) return std::nullopt;
  EVP_PKEY* k = nullptr;
  X509* c = nullptr;
  const int ok = PKCS12_parse(p12, password.c_str(), &k, &c, nullptr);
  PKCS12_free(p12);
  PKey key(k);
  X509P cert(c);
  if (ok != 1 || !key || !cert) return std::nullopt;
  return KeyCert{key_pem(key.get()), cert_pem(cert.get())};
}

std::string cert_fingerprint_der(const std::string& der) {
  return sha256_hex(der);
}
std::string cert_fingerprint_pem(const std::string& pem) {
  X509P c = load_cert(pem);
  if (!c) return {};
  unsigned char* der = nullptr;
  int n = i2d_X509(c.get(), &der);
  if (n <= 0) return {};
  std::string s(reinterpret_cast<char*>(der), static_cast<size_t>(n));
  OPENSSL_free(der);
  return sha256_hex(s);
}
std::string cert_common_name(const std::string& pem) {
  X509P c = load_cert(pem);
  if (!c) return {};
  char buf[256] = {0};
  X509_NAME_get_text_by_NID(X509_get_subject_name(c.get()), NID_commonName, buf, sizeof buf);
  return buf;
}
std::optional<int64_t> cert_not_after_unix(const std::string& pem) {
  X509P c = load_cert(pem);
  if (!c) return std::nullopt;
  struct tm tm{};
  if (!ASN1_TIME_to_tm(X509_get0_notAfter(c.get()), &tm)) return std::nullopt;
#ifdef _WIN32
  return static_cast<int64_t>(_mkgmtime(&tm));
#else
  return static_cast<int64_t>(timegm(&tm));
#endif
}

}  // namespace gl::crypto
