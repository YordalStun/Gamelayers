#!/bin/bash
cd "$(dirname "$0")/.."; export NUMBA_NUM_THREADS=1; until grep -q WIDE t/wide.log; do sleep 2; done
for p in 0 1 2; do ./bvenv/bin/python rsz/demo.py run $p/3 & done; wait
ffmpeg -y -v error -framerate 30 -i rsz/fr/%04d.jpg -c:v libx264 -crf 21 -preset medium -pix_fmt yuv420p -movflags +faststart out/resize.mp4; echo "DEMO $(ls rsz/fr | wc -l)"
