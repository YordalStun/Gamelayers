#!/bin/sh
# build.sh <compiler> <out>
"$1" -std=c++20 -O1 -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -municode \
  -Itools/probe/fake -Iclient/src -Icommon/include -Ithird_party \
  tools/probe/probe.cpp client/src/ui/player.cpp common/src/audio_match.cpp common/src/log.cpp common/src/util.cpp -o "$2" -static \
  -lmfplay -lmfplat -lmf -lmfuuid -lmfreadwrite -lole32 -lgdi32 -luser32 -lpropsys -loleaut32 -lws2_32 -lshlwapi -lbcrypt -lwinmm
