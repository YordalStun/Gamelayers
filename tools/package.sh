#!/usr/bin/env bash
# Packages build output into zips named with the shared build number, e.g.
#   GameLayers-0.1.0-build57-win64.zip
#   GameLayersServer-0.1.0-build57-win64.zip
#   GameLayersServer-0.1.0-build57-linux-x64.tar.gz
# Usage: tools/package.sh <build-dir> <out-dir> <win64|linux-x64>
set -euo pipefail
BUILD="$1"; OUT="$2"; PLATFORM="$3"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAMP="$(cat "$BUILD/generated/gl/build_info.h.txt")"         # "0.1.0 build 57 (abc1234)"
VER="$(echo "$STAMP" | awk '{print $1}')"
NUM="$(echo "$STAMP" | awk '{print $3}')"
LABEL="${VER}-build${NUM}"
mkdir -p "$OUT"
echo "$STAMP" > "$OUT/BUILD.txt"
echo "label=$LABEL" > "$OUT/label.env"

if [ "$PLATFORM" = "win64" ]; then
  if [ -f "$BUILD/client/GameLayers.exe" ]; then
    D="$OUT/GameLayers-$LABEL-win64"; rm -rf "$D"; mkdir -p "$D/licenses"
    cp "$BUILD/client/GameLayers.exe" "$D/"
    cp "$ROOT"/third_party/ffmpeg-win64/bin/*.dll "$D/"
    cp "$ROOT/third_party/ffmpeg-win64/LICENSE-FFmpeg.txt" "$D/licenses/"
    echo "$STAMP" > "$D/BUILD.txt"
    (cd "$OUT" && zip -qr "GameLayers-$LABEL-win64.zip" "GameLayers-$LABEL-win64")
  fi
  D="$OUT/GameLayersServer-$LABEL-win64"; rm -rf "$D"; mkdir -p "$D/licenses"
  cp "$BUILD/server/gl_server.exe" "$D/"
  cp "$ROOT/third_party/openssl-win64/LICENSE-OpenSSL.txt" "$D/licenses/"
  cp "$ROOT/docs/SERVER.md" "$D/README.md" 2>/dev/null || true
  echo "$STAMP" > "$D/BUILD.txt"
  (cd "$OUT" && zip -qr "GameLayersServer-$LABEL-win64.zip" "GameLayersServer-$LABEL-win64")
  mkdir -p "$OUT/tests" && cp "$BUILD/tests/gl_tests.exe" "$OUT/tests/"
else
  D="$OUT/GameLayersServer-$LABEL-$PLATFORM"; rm -rf "$D"; mkdir -p "$D"
  cp "$BUILD/server/gl_server" "$D/"
  cp "$ROOT/docs/SERVER.md" "$D/README.md" 2>/dev/null || true
  echo "$STAMP" > "$D/BUILD.txt"
  (cd "$OUT" && tar czf "GameLayersServer-$LABEL-$PLATFORM.tar.gz" "GameLayersServer-$LABEL-$PLATFORM")
fi
echo "Packaged $LABEL ($PLATFORM) into $OUT"
