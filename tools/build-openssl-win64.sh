#!/usr/bin/env bash
# Builds OpenSSL (static, Apache-2.0) for Windows x64 with MinGW-w64.
# Used by the Windows build of the friend server (HTTPS + client certificates).
# Output: third_party/openssl-win64/{include,lib64}
set -euo pipefail
OPENSSL_VERSION="${OPENSSL_VERSION:-3.5.4}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/third_party/openssl-win64}"
WORK="${WORK:-$ROOT/build/openssl-src}"
JOBS="${JOBS:-$(nproc)}"
CROSS="${CROSS:-x86_64-w64-mingw32}"
if [ -f "$OUT/.stamp-$OPENSSL_VERSION" ]; then echo "OpenSSL $OPENSSL_VERSION already built"; exit 0; fi
mkdir -p "$WORK" && cd "$WORK"
[ -f "openssl-$OPENSSL_VERSION.tar.gz" ] || curl -fsSL -o "openssl-$OPENSSL_VERSION.tar.gz" "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz"
rm -rf "openssl-$OPENSSL_VERSION" && tar xzf "openssl-$OPENSSL_VERSION.tar.gz" && cd "openssl-$OPENSSL_VERSION"
./Configure mingw64 --cross-compile-prefix="$CROSS-" --prefix="$OUT" --libdir=lib64 \
  no-shared no-tests no-docs no-apps no-legacy no-engine no-dso >"$WORK/configure.log" 2>&1 || { tail -30 "$WORK/configure.log"; exit 1; }
make -j"$JOBS" build_libs >"$WORK/make.log" 2>&1 || { tail -30 "$WORK/make.log"; exit 1; }
make install_dev >/dev/null
cp LICENSE.txt "$OUT/LICENSE-OpenSSL.txt"
touch "$OUT/.stamp-$OPENSSL_VERSION"
echo "OpenSSL $OPENSSL_VERSION built in $OUT"
