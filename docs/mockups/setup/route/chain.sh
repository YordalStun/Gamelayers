#!/bin/bash
# waits for the walk's pictures, makes the five resting pictures, then the clip
cd "$(dirname "$0")"; while [ $(ls w1/*.exr | wc -l) -lt $(tr ',' '\n' < order.txt | wc -l) ]; do sleep 5; done; sleep 4
./still.sh 1280 16 w2 80,160,239,317,394; echo STILLS; PY=../forest/bvenv/bin/python; echo -3 > /proc/self/autogroup
for p in 0 1 2 3; do $PY film.py part $p 4 240 1425 2>&1 | tail -3 & done; wait; for p in 0 1 2 3; do $PY film.py part $p 4 0 240 2>&1 | tail -3 & done; wait
ls ff | wc -l; ffmpeg -y -v error -framerate 30 -i ff/%04d.jpg -i route.wav -c:v libx264 -crf 18 -preset medium -pix_fmt yuv420p -c:a aac -b:a 192k -shortest -movflags +faststart recommended-route.mp4; ls -la recommended-route.mp4; echo CLIP
