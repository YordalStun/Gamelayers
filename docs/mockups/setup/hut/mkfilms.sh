#!/bin/bash
# the two draft films: put together what is ready, wait for the last pictures, then the rest, then sound
cd "$(dirname "$0")"; echo 900 > /proc/self/oom_score_adj; export NUMBA_NUM_THREADS=1 OMP_NUM_THREADS=1; P=../forest/bvenv/bin/python; f(){ nice -n 4 $P film2.py "$@" 2>&1 | grep -E "Error|line " ; }
f yes part 0 1 0 480 & f yes part 0 1 606 980 & f yes part 0 1 980 1368 & f no part 0 1 0 276 & 
for i in $(seq 1 180); do M=0; for k in $(tr ',\n' '  ' < oa.txt); do [ -s o/$(printf %03d $k).exr ] || M=1; done; [ $M = 0 ] && break; sleep 10; done; sleep 5
echo "pictures complete $(date +%T)"; f yes part 0 1 480 543 & f yes part 0 1 543 606 & wait
for w in yes no; do ffmpeg -y -v error -framerate 30 -i f$w/%04d.jpg -i $w.wav -c:v libx264 -crf 17 -preset medium -pix_fmt yuv420p -c:a aac -b:a 256k -shortest -movflags +faststart setup-crew-$w.mp4; ls -la setup-crew-$w.mp4; done; echo "FILMS_DONE $(date +%T)"
