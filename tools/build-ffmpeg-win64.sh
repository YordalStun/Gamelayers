#!/usr/bin/env bash
# Builds a trimmed, LGPL-only FFmpeg for Windows x64 with MinGW-w64.
# Only what Game Layers needs: MKV/MP4 mux and demux, AAC, NVENC (H.264,
# HEVC, AV1), Windows Media Foundation encoders (software fallback),
# H.264/HEVC decode for verification, D3D11 hardware frames.
# Output: third_party/ffmpeg-win64/{include,lib,bin}
set -euo pipefail

FFMPEG_VERSION="${FFMPEG_VERSION:-8.0.1}"
NVHEADERS_VERSION="${NVHEADERS_VERSION:-13.0.19.0}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/third_party/ffmpeg-win64}"
WORK="${WORK:-$ROOT/build/ffmpeg-src}"
JOBS="${JOBS:-$(nproc)}"
CROSS="${CROSS:-x86_64-w64-mingw32}"

# Bump when the configure flags change, so cached builds are redone.
RECIPE=4  # 3: Windows threads, winpthread linked in. 4: D3D11 hardware decoding (overnight compression)
STAMP="$OUT/.stamp-$FFMPEG_VERSION-r$RECIPE"
if [ -f "$STAMP" ]; then
  echo "FFmpeg $FFMPEG_VERSION already built in $OUT"; exit 0
fi

mkdir -p "$WORK" && cd "$WORK"
[ -f "ffmpeg-$FFMPEG_VERSION.tar.xz" ] || curl -fsSL -o "ffmpeg-$FFMPEG_VERSION.tar.xz" "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz"
[ -f "nv-codec-headers-$NVHEADERS_VERSION.tar.gz" ] || curl -fsSL -o "nv-codec-headers-$NVHEADERS_VERSION.tar.gz" "https://github.com/FFmpeg/nv-codec-headers/releases/download/n$NVHEADERS_VERSION/nv-codec-headers-$NVHEADERS_VERSION.tar.gz"
rm -rf "ffmpeg-$FFMPEG_VERSION" "nv-codec-headers-$NVHEADERS_VERSION"
tar xf "ffmpeg-$FFMPEG_VERSION.tar.xz"
tar xzf "nv-codec-headers-$NVHEADERS_VERSION.tar.gz"

# nv-codec-headers is header-only (MIT). Install into a private prefix.
NVPREFIX="$WORK/nvprefix"
make -C "nv-codec-headers-$NVHEADERS_VERSION" PREFIX="$NVPREFIX" install >/dev/null

cd "ffmpeg-$FFMPEG_VERSION"
PKG_CONFIG_PATH="$NVPREFIX/lib/pkgconfig" ./configure \
  --prefix="$OUT" \
  --target-os=mingw32 --arch=x86_64 --cross-prefix="$CROSS-" \
  --pkg-config=pkg-config --pkg-config-flags=--static \
  --enable-shared --disable-static \
  --disable-programs --disable-doc --disable-debug \
  --disable-autodetect --disable-network --disable-avdevice --disable-avfilter \
  --disable-everything --disable-x86asm \
  --enable-w32threads --disable-pthreads \
  --enable-ffnvcodec --enable-nvenc \
  --enable-d3d11va --enable-mediafoundation \
  --enable-encoder=h264_nvenc,hevc_nvenc,av1_nvenc,h264_mf,hevc_mf,aac \
  --enable-decoder=h264,hevc,aac \
  --enable-hwaccel=h264_d3d11va,hevc_d3d11va,h264_d3d11va2,hevc_d3d11va2 \
  --enable-muxer=matroska,mp4,mov \
  --enable-demuxer=matroska,mov \
  --enable-parser=h264,hevc,av1,aac \
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc,extract_extradata,av1_frame_split \
  --enable-protocol=file \
  --enable-swscale --enable-swresample \
  --extra-cflags="-O2" --extra-ldflags="-static-libgcc" --extra-libs="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic" >"$WORK/configure.log" 2>&1 || { tail -40 "$WORK/configure.log"; exit 1; }

rm -rf "$OUT"
make -j"$JOBS" >"$WORK/make.log" 2>&1 || { tail -40 "$WORK/make.log"; exit 1; }
make install >/dev/null
# Import libs land in bin/ for MinGW shared builds; keep them in lib/.
mv "$OUT"/bin/*.lib "$OUT/lib/" 2>/dev/null || true
cp COPYING.LGPLv2.1 "$OUT/LICENSE-FFmpeg.txt"
rm -f "$OUT"/.stamp-*
touch "$STAMP"
echo "FFmpeg $FFMPEG_VERSION built:"; du -sh "$OUT"/bin/*.dll
