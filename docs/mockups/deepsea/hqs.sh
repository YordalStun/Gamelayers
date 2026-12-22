#!/bin/bash
# full-quality Deep Sea stills, 2560 x 1440: waits for the drafts, skips anything finished, safe to stop and start.  hqs.sh <seconds>
cd "$(dirname "$0")"; END=$(( $(date +%s)+$1 )); left(){ echo $(( END-$(date +%s) )); }; echo 8 > /proc/self/autogroup 2>/dev/null
until grep -q ALLSEA t/all3.log; do sleep 3; [ $(left) -gt 60 ] || exit 0; done
for k in lib set match game crew; do
  [ -f hq/$k.done ] && continue; l=$(left); [ $l -gt 60 ] || exit 0; rm -rf hq/tmp_$k
  timeout -k 5 $l ./bvenv/bin/python render.py 2560 64 hq/tmp_$k $k 2>&1 | grep -E "^done|Error|Traceback" >> hq/log.txt
  if [ -f hq/tmp_$k/${k}_a.exr ] && { [ $k = crew ] || [ -f hq/tmp_$k/${k}_s.exr ]; } && tail -1 hq/log.txt | grep -q "^done $k"; then mv hq/tmp_$k/*.exr hq/ && touch hq/$k.done && rmdir hq/tmp_$k; fi
done; ls hq/*.done | wc -l >> hq/log.txt; echo STILLS >> hq/log.txt; cat hq/log.txt
