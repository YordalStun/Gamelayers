#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace gl {

// Our own signature on a release's update.json, in the file update.json.sig beside it: ECDSA P-256 over
// the exact bytes, made by tools/sign-release.ps1 with a key that isn't on GitHub. The list has every
// file's fingerprint, so this covers the whole release.
//
// The public halves, as that script shows them (base64 of X and Y). More than one: any of them will do,
// so a new key can go out before the old one stops. EMPTY = SIGNATURES AREN'T ASKED FOR.
inline const std::vector<std::string> kReleaseKeys = {
    "BmJSLo1sGsEaC8C/Ps08iIJKbrb8vkblcfpvobEPivbkrnxyD88febR79mVB1EgU2L3Fi9NMU+PxG/hMDgN5dA==",  // made 26 December 2026
};

inline constexpr const char* kSignatureEnd = ".sig";

// base64 of exactly 64 bytes, with white space around it at most. Both keys and signatures are that.
std::optional<std::string> read_64(const std::string& text);

// Is `list` signed by one of `keys`? `verify` does the sums, with what the system has for that:
// 64 bytes of key, the text, 64 bytes of signature.
using Verify = std::function<bool(const std::string& key, const std::string& text, const std::string& signature)>;
bool signed_by_us(const std::string& list, const std::string& signature, const std::vector<std::string>& keys, const Verify& verify);

}  // namespace gl
