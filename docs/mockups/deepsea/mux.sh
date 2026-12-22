#!/bin/bash
cd "$(dirname "$0")"; for f in out/a_*.mp4 out/*_*.mp4 out/splash.mp4; do n=$(basename $f .mp4); case $n in s_*) continue;; a_*) s=snd/bed_${n#a_}.wav;; *) s=snd/$n.wav;; esac; [ -f $s ] || { echo "no sound $n"; continue; }; ffmpeg -y -v error -i $f -i $s -map 0:v -map 1:a -c:v copy -c:a aac -b:a 160k -movflags +faststart site/v/$n.mp4; done
for n in badge quad penta ace resize; do [ -f out/$n.mp4 ] && cp out/$n.mp4 site/v/; done
for f in site/v/*.mp4; do n=$(basename $f .mp4); case $n in splash) t=1.3;; badge|quad|penta|ace) t=1.8;; a_*) t=3;; resize) t=9.4;; *) t=1.35;; esac; c="scale=720:-1"; case $n in badge|quad|penta|ace) c="crop=760:440:260:0,scale=720:-1";; esac; ffmpeg -y -v error -ss $t -i $f -frames:v 1 -vf $c -q:v 4 site/p/$n.jpg; done
for f in site/v/*.mp4; do echo "$(basename $f) $(ffprobe -v error -show_entries stream=codec_type,duration -of csv=p=0 $f | tr '\n' ' ') $(( $(stat -c %s $f)/1000 ))kB"; done
