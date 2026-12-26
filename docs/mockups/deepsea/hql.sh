#!/bin/bash
# full-quality loops and their videos: takes each place as soon as its still is ready.  hql.sh <seconds>
cd "$(dirname "$0")"; END=$(( $(date +%s)+$1 )); left(){ echo $(( END-$(date +%s) )); }; echo 8 > /proc/self/autogroup 2>/dev/null; mkdir -p hq/v
for k in lib set match game crew; do
  [ -f hq/v/$k.mp4 ] && continue; until [ -f hq/$k.done ]; do sleep 3; [ $(left) -gt 60 ] || exit 0; done
  for p in 0 1 2; do timeout -k 5 $(left) ./bvenv/bin/python loops_hq.py $p/3 $k 2>&1 | grep -E "^part|Error" & done; wait; n=$(ls hq/fo/$k | grep -vc "\.t\."); echo "$k $n pictures"
  [ "$n" = 300 ] && ffmpeg -y -v error -framerate 30 -i hq/fo/$k/%03d.jpg -c:v libx264 -crf 16 -preset slow -pix_fmt yuv420p hq/v/tmp.mp4 && mv hq/v/tmp.mp4 hq/v/$k.mp4 && echo "video $k"
done; echo LOOPS
