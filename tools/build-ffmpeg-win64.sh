#!/usr/bin/env bash
# Builds a trimmed, LGPL-only FFmpeg for Windows x64 with MinGW-w64.
# Only what Game Layers needs: MKV/MP4 mux and demux, AAC, NVENC (H.264,
# HEVC, AV1), Windows Media Foundation encoders (software fallback), AV1 and
# H.266 on the processor for shrinking old matches (SVT-AV1 and VVenC, both BSD),
# H.264/HEVC decode for verification, D3D11 hardware frames.
# ffmpeg.exe, ffprobe.exe and the filter library are for the server package only:
# the server runs them to shrink shared games in its quiet hours.
# Output: third_party/ffmpeg-win64/{include,lib,bin}
set -euo pipefail

FFMPEG_VERSION="${FFMPEG_VERSION:-8.0.1}"
NVHEADERS_VERSION="${NVHEADERS_VERSION:-13.0.19.0}"
SVTAV1_VERSION="${SVTAV1_VERSION:-3.1.2}"
VVENC_VERSION="${VVENC_VERSION:-1.13.1}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/third_party/ffmpeg-win64}"
WORK="${WORK:-$ROOT/build/ffmpeg-src}"
JOBS="${JOBS:-$(nproc)}"
CROSS="${CROSS:-x86_64-w64-mingw32}"

# Bump when the configure flags change, so cached builds are redone.
RECIPE=6  # 3: Windows threads, winpthread linked in. 4: D3D11 hardware decoding (overnight compression)
          # 5: SVT-AV1 and VVenC encoders, H.266 decoding. 6: ffmpeg.exe and ffprobe.exe for the server
STAMP="$OUT/.stamp-$FFMPEG_VERSION-r$RECIPE"
if [ -f "$STAMP" ]; then
  echo "FFmpeg $FFMPEG_VERSION already built in $OUT"; exit 0
fi

mkdir -p "$WORK" && cd "$WORK"
[ -f "ffmpeg-$FFMPEG_VERSION.tar.xz" ] || curl -fsSL -o "ffmpeg-$FFMPEG_VERSION.tar.xz" "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz"
[ -f "nv-codec-headers-$NVHEADERS_VERSION.tar.gz" ] || curl -fsSL -o "nv-codec-headers-$NVHEADERS_VERSION.tar.gz" "https://github.com/FFmpeg/nv-codec-headers/releases/download/n$NVHEADERS_VERSION/nv-codec-headers-$NVHEADERS_VERSION.tar.gz"
[ -f "svt-av1-$SVTAV1_VERSION.tar.gz" ] || curl -fsSL -o "svt-av1-$SVTAV1_VERSION.tar.gz" "https://gitlab.com/AOMediaCodec/SVT-AV1/-/archive/v$SVTAV1_VERSION/SVT-AV1-v$SVTAV1_VERSION.tar.gz"
[ -f "vvenc-$VVENC_VERSION.tar.gz" ] || curl -fsSL -o "vvenc-$VVENC_VERSION.tar.gz" "https://github.com/fraunhoferhhi/vvenc/archive/refs/tags/v$VVENC_VERSION.tar.gz"
rm -rf "ffmpeg-$FFMPEG_VERSION" "nv-codec-headers-$NVHEADERS_VERSION" "SVT-AV1-v$SVTAV1_VERSION" "vvenc-$VVENC_VERSION" codecs
tar xf "ffmpeg-$FFMPEG_VERSION.tar.xz"
tar xzf "nv-codec-headers-$NVHEADERS_VERSION.tar.gz"
tar xzf "svt-av1-$SVTAV1_VERSION.tar.gz"
tar xzf "vvenc-$VVENC_VERSION.tar.gz"

# nv-codec-headers is header-only (MIT). Install into a private prefix.
NVPREFIX="$WORK/nvprefix"
make -C "nv-codec-headers-$NVHEADERS_VERSION" PREFIX="$NVPREFIX" install >/dev/null

# Static encoder libraries, linked into avcodec. The -posix compilers have C++ threads.
posix() { command -v "$CROSS-$1-posix" || command -v "$CROSS-$1"; }
cat > toolchain.cmake <<EOF
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $(posix gcc))
set(CMAKE_CXX_COMPILER $(posix g++))
set(CMAKE_RC_COMPILER $CROSS-windres)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
EOF
CODECS="$WORK/codecs"
lib() {  # lib <name> <source folder> <options...>
  local name="$1" src="$2"; shift 2
  { cmake -S "$src" -B "$CODECS/build-$name" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$WORK/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
      -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$CODECS" -DCMAKE_INSTALL_LIBDIR=lib "$@" &&
    ninja -C "$CODECS/build-$name" -j"$JOBS" install; } >"$WORK/$name.log" 2>&1 || { tail -40 "$WORK/$name.log"; exit 1; }
}
lib svtav1 "SVT-AV1-v$SVTAV1_VERSION" -DBUILD_APPS=OFF -DBUILD_TESTING=OFF
lib vvenc "vvenc-$VVENC_VERSION" -DVVENC_INSTALL_FULLFEATURE_APP=OFF -DVVENC_ENABLE_LINK_TIME_OPT=OFF
# Its own list pulls in the shared C++ and thread libraries; --extra-libs below links the static ones.
sed -i 's/^Libs.private:.*/Libs.private:/' "$CODECS/lib/pkgconfig/libvvenc.pc"

cd "ffmpeg-$FFMPEG_VERSION"
PKG_CONFIG_PATH="$NVPREFIX/lib/pkgconfig:$CODECS/lib/pkgconfig" ./configure \
  --prefix="$OUT" \
  --target-os=mingw32 --arch=x86_64 --cross-prefix="$CROSS-" \
  --pkg-config=pkg-config --pkg-config-flags=--static \
  --enable-shared --disable-static \
  --disable-programs --disable-doc --disable-debug \
  --disable-autodetect --disable-network --disable-avdevice \
  --disable-everything --disable-x86asm \
  --enable-ffmpeg --enable-ffprobe --enable-filter=scale,fps \
  --enable-w32threads --disable-pthreads \
  --enable-ffnvcodec --enable-nvenc --enable-libsvtav1 --enable-libvvenc \
  --enable-d3d11va --enable-mediafoundation \
  --enable-encoder=h264_nvenc,hevc_nvenc,av1_nvenc,h264_mf,hevc_mf,libsvtav1,libvvenc,aac,wrapped_avframe \
  --enable-decoder=h264,hevc,vvc,aac,rawvideo \
  --enable-hwaccel=h264_d3d11va,hevc_d3d11va,h264_d3d11va2,hevc_d3d11va2 \
  --enable-muxer=matroska,mp4,mov,null,streamhash \
  --enable-demuxer=matroska,mov,rawvideo \
  --enable-parser=h264,hevc,vvc,av1,aac \
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,vvc_mp4toannexb,aac_adtstoasc,extract_extradata,av1_frame_split \
  --enable-protocol=file,pipe \
  --enable-swscale --enable-swresample \
  --extra-cflags="-O2" --extra-ldflags="-static-libgcc" --extra-libs="-Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic" >"$WORK/configure.log" 2>&1 || { tail -40 "$WORK/configure.log"; exit 1; }

rm -rf "$OUT"
make -j"$JOBS" >"$WORK/make.log" 2>&1 || { tail -40 "$WORK/make.log"; exit 1; }
make install >/dev/null
# Import libs land in bin/ for MinGW shared builds; keep them in lib/.
mv "$OUT"/bin/*.lib "$OUT/lib/" 2>/dev/null || true
cp COPYING.LGPLv2.1 "$OUT/LICENSE-FFmpeg.txt"
cat "../SVT-AV1-v$SVTAV1_VERSION"/{LICENSE,PATENTS}.md >"$OUT/LICENSE-SVT-AV1.txt"
cp "../vvenc-$VVENC_VERSION/LICENSE.txt" "$OUT/LICENSE-VVenC.txt"
rm -f "$OUT"/.stamp-*
touch "$STAMP"
echo "FFmpeg $FFMPEG_VERSION built:"; du -sh "$OUT"/bin/*.dll
