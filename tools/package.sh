#!/usr/bin/env bash
# Packages build output into zips named with the shared build number, e.g.
#   LobbyTapes-0.1.0-build57-win64.zip
#   LobbyTapesServer-0.1.0-build57-win64.zip
#   LobbyTapesServer-0.1.0-build57-linux-x64.tar.gz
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

# Every DLL a shipped .exe/.dll needs must be in the package or be part of
# Windows itself. (CI machines have extra runtimes installed that users don't,
# e.g. libwinpthread-1.dll from Git for Windows, so testing there can't catch this.)
SYSTEM_DLLS="kernel32 user32 gdi32 advapi32 shell32 ole32 oleaut32 comctl32 comdlg32 crypt32 bcrypt ws2_32 iphlpapi \
  msvcrt d2d1 d3d11 dxgi dwrite dwmapi uxtheme shcore winhttp winmm mmdevapi mfplat mf mfreadwrite mfplay psapi \
  secur32 ncrypt userenv version setupapi cfgmgr32 propsys windowscodecs avrt ksuser ntdll"
check_deps() {
  local dir="$1" bad=0
  for f in "$dir"/*.exe "$dir"/*.dll; do
    [ -f "$f" ] || continue
    for dep in $(x86_64-w64-mingw32-objdump -p "$f" | awk '/DLL Name:/ {print $3}'); do
      local low; low="$(echo "$dep" | tr 'A-Z' 'a-z')"
      [[ "$low" == api-ms-win-* || "$low" == ext-ms-win-* ]] && continue
      [ -f "$dir/$dep" ] && continue
      echo " $SYSTEM_DLLS " | grep -q " ${low%.dll} " && continue
      echo "ERROR: $(basename "$f") needs $dep, which is not in the package or part of Windows"; bad=1
    done
  done
  return $bad
}

if [ "$PLATFORM" = "win64" ]; then
  if [ -f "$BUILD/client/LobbyTapes.exe" ]; then
    D="$OUT/LobbyTapes-$LABEL-win64"; rm -rf "$D"; mkdir -p "$D/licenses"
    cp "$BUILD/client/LobbyTapes.exe" "$BUILD/client/LobbyTapesTruck.dll" "$D/"
    cp "$ROOT/client/res/splash.mp4" "$D/"
    cp "$ROOT/third_party/scs-sdk/LICENSE.txt" "$D/licenses/LICENSE-SCS-SDK.txt"
    cp "$ROOT"/third_party/ffmpeg-win64/bin/*.dll "$D/"
    rm -f "$D"/avfilter-*.dll  # only ffmpeg.exe, on the server, uses it
    cp "$ROOT"/third_party/ffmpeg-win64/LICENSE-*.txt "$D/licenses/"
    echo "$STAMP" > "$D/BUILD.txt"
    check_deps "$D"
    (cd "$OUT" && zip -qr "LobbyTapes-$LABEL-win64.zip" "LobbyTapes-$LABEL-win64")
    # The small setup people download first. On its own, because it runs before anything else is there.
    T="$OUT/small-setup"; rm -rf "$T"; mkdir -p "$T"
    cp "$BUILD/client/Lobby-Tapes-Setup.exe" "$T/"
    check_deps "$T"
    cp "$T/Lobby-Tapes-Setup.exe" "$OUT/"
    # Installer (per-user, no admin) when NSIS is available.
    if command -v makensis >/dev/null; then
      L="$(cd "$OUT" && pwd)/nsis-lists"; rm -rf "$L"; mkdir -p "$L"
      : > "$L/files.nsh"; : > "$L/unfiles.nsh"
      (cd "$D" && find . -type f | sed 's|^\./||' | sort) | while read -r f; do
        win="${f//\//\\}"
        sub="$(dirname "$f")"
        if [ "$sub" = "." ]; then echo "SetOutPath \"\$INSTDIR\"" >> "$L/files.nsh"
        else echo "SetOutPath \"\$INSTDIR\\${sub//\//\\}\"" >> "$L/files.nsh"; fi
        echo "File \"$(cd "$D" && pwd)/$f\"" >> "$L/files.nsh"
        echo "Delete \"\$INSTDIR\\$win\"" >> "$L/unfiles.nsh"
      done
      echo "SetOutPath \"\$INSTDIR\"" >> "$L/files.nsh"
      makensis -V2 -DLIST="$L" -DVER="$VER" -DNUM="$NUM" -DOUT="$(cd "$OUT" && pwd)/LobbyTapes-Setup-$LABEL.exe" \
        "$ROOT/installer/lobbytapes.nsi"
      echo "Installer: LobbyTapes-Setup-$LABEL.exe"
    else
      echo "makensis not found: no installer this time"
    fi
  fi
  D="$OUT/LobbyTapesServer-$LABEL-win64"; rm -rf "$D"; mkdir -p "$D/licenses"
  cp "$BUILD/server/gl_server.exe" "$D/"
  cp "$ROOT/third_party/openssl-win64/LICENSE-OpenSSL.txt" "$D/licenses/"
  # ffmpeg makes shared videos smaller in the quiet hours. On Linux it's a system package.
  cp "$ROOT"/third_party/ffmpeg-win64/bin/{ffmpeg,ffprobe}.exe "$ROOT"/third_party/ffmpeg-win64/bin/*.dll "$D/"
  cp "$ROOT"/third_party/ffmpeg-win64/LICENSE-*.txt "$D/licenses/"
  cp "$ROOT/docs/SERVER.md" "$D/README.md" 2>/dev/null || true
  echo "$STAMP" > "$D/BUILD.txt"
  check_deps "$D"
  (cd "$OUT" && zip -qr "LobbyTapesServer-$LABEL-win64.zip" "LobbyTapesServer-$LABEL-win64")
  mkdir -p "$OUT/tests" && cp "$BUILD/tests/gl_tests.exe" "$OUT/tests/"
  cp -r "$ROOT/packs" "$OUT/tests/packs" && cp -r "$ROOT/tests/packs" "$OUT/tests/samples"
else
  D="$OUT/LobbyTapesServer-$LABEL-$PLATFORM"; rm -rf "$D"; mkdir -p "$D"
  cp "$BUILD/server/gl_server" "$D/"
  cp "$ROOT/docs/SERVER.md" "$D/README.md" 2>/dev/null || true
  echo "$STAMP" > "$D/BUILD.txt"
  (cd "$OUT" && tar czf "LobbyTapesServer-$LABEL-$PLATFORM.tar.gz" "LobbyTapesServer-$LABEL-$PLATFORM")
fi
echo "Packaged $LABEL ($PLATFORM) into $OUT"
