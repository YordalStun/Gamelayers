#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// Thin wrappers over OpenSSL for the friend server.
namespace gl::crypto {

std::string random_bytes(size_t n);
std::string random_token(size_t bytes = 32);         // hex
std::string random_code(size_t len, const char* alphabet);
std::string sha256_hex(const std::string& data);
std::string sha256_file(const std::filesystem::path& file);  // empty if it can't be read
std::string hex(const std::string& bin);
std::string base64(const std::string& bin);
std::optional<std::string> unbase64(const std::string& text);

// ECDSA P-256 with SHA-256. key: X and Y, signature: r and s, 64 bytes each.
bool verify_p256(const std::string& key, const std::string& text, const std::string& signature);

// Password storage: "pbkdf2-sha256$<iterations>$<salt hex>$<hash hex>"
std::string hash_password(const std::string& password, int iterations = 210000);
bool verify_password(const std::string& password, const std::string& stored);

// Certificates. Keys are EC P-256. Everything is PEM text unless noted.
struct KeyCert {
  std::string key_pem;
  std::string cert_pem;
};
std::optional<KeyCert> make_ca(const std::string& common_name, int days);
// Server TLS certificate with subjectAltName for every host (DNS names or IPs).
std::optional<KeyCert> make_server_cert(const KeyCert& ca, const std::vector<std::string>& hosts, int days);
// Client (device) certificate. role goes in OU, user name in CN.
std::optional<KeyCert> make_client_cert(const KeyCert& ca, const std::string& user, const std::string& role, int days);
// PKCS#12 bundle (binary) that Windows can import, 3DES/SHA1 for wide compatibility.
std::optional<std::string> make_pkcs12(const KeyCert& kc, const std::string& ca_pem, const std::string& friendly_name,
                                       const std::string& password);

// The key and certificate back out of a bundle; nothing if the password is wrong.
std::optional<KeyCert> open_pkcs12(const std::string& bundle, const std::string& password);

std::string cert_fingerprint_pem(const std::string& cert_pem);  // SHA-256 of DER, hex
std::string cert_fingerprint_der(const std::string& der);
std::string cert_common_name(const std::string& cert_pem);
std::optional<int64_t> cert_not_after_unix(const std::string& cert_pem);

}  // namespace gl::crypto
