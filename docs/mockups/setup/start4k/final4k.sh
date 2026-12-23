#!/bin/bash
# final4k.sh: the finished 4K start with sound 4, and the quiet tick when the mouse moves onto a button (6.36 s); plus a small copy that plays on anything
cd "$(dirname "$0")"; n=$(ls fk/[0-9]*.jpg | wc -l); [ "$n" = 240 ] || { echo "only $n frames"; exit 1; }
[ -f start4k.wav ] || ffmpeg -y -v error -i dr/4.wav -i ui/A_h.wav -filter_complex "[1:a]adelay=${TICK:-6360}:all=1[t];[0:a][t]amix=inputs=2:normalize=0:duration=first[a]" -map "[a]" -c:a pcm_s24le start4k.wav
case $1 in
4k) ffmpeg -y -v error -framerate 30 -i fk/%03d.jpg -i start4k.wav -map 0:v -map 1:a -t 8 -c:v libx264 -preset medium -crf ${CRF:-17} -tune film -pix_fmt yuv420p -color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 -vf "scale=in_range=pc:out_range=tv:out_color_matrix=bt709:flags=lanczos" -c:a aac -b:a 320k -movflags +faststart welcome-aboard-4k.mp4;;
small) ffmpeg -y -v error -framerate 30 -i fk/%03d.jpg -i start4k.wav -map 0:v -map 1:a -t 8 -c:v libx264 -preset medium -crf 17 -pix_fmt yuv420p -vf "scale=1800:1080:in_range=pc:out_range=tv:out_color_matrix=bt709:flags=lanczos" -colorspace bt709 -color_primaries bt709 -color_trc bt709 -c:a aac -b:a 256k -movflags +faststart welcome-aboard-1080.mp4;;
esac; ls -la welcome-aboard-*.mp4 | cut -c20-
