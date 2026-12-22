#!/bin/bash
# start screen clip: text, pictures, then the video
cd "$(dirname "$0")"; node ov.js 300 || exit 1
for p in 0 1 2 3; do ../forest/bvenv/bin/python open.py $p 4 2>&1 | grep -E "^part|Error" & done; wait
ffmpeg -y -v error -framerate 30 -i f/%03d.jpg -c:v libx264 -crf 17 -preset medium -pix_fmt yuv420p start_mute.mp4 && echo PICTURE
