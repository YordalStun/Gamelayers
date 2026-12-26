#!/bin/bash
echo 1000 > /proc/self/oom_score_adj 2>/dev/null
# go.sh [seconds] : works through jobs/order; finished pictures are skipped, a renderer that stops early starts again
cd "$(dirname "$0")/../forest"; export PYTHONPATH=.; export UNTIL=$(( $(date +%s) + ${1:-7100} )); echo 6 > /proc/self/autogroup 2>/dev/null
while read -r name dr mode ex; do
  OPEN= TAG=; [ "$ex" = OPEN ] && export OPEN=1 TAG=o || unset OPEN TAG; case $name in leg[1-6]|plate[1-6]|leaf*) export FAR=1;; *) unset FAR;; esac; bad=0; n0=$(ls ../fin/$dr 2>/dev/null | wc -l)
  while [ $bad -lt 3 ]; do
    MODE=$mode ./bvenv/bin/python -u ../fin/fin.py 3840 ../fin/$dr @../fin/jobs/$name 2>&1 | grep --line-buffered -E "^done|ALLDONE|PAUSE|Error|Killed" | grep --line-buffered -v CUEW >> ../fin/jobs/$name.log
    tail -1 ../fin/jobs/$name.log | grep -q PAUSE && { echo "$(date +%H:%M) pause between two pictures in $name"; exit 0; }
    tail -1 ../fin/jobs/$name.log | grep -q ALLDONE && { echo "$(date +%H:%M) $name finished"; break; }; n1=$(ls ../fin/$dr 2>/dev/null | wc -l); [ $n1 -gt $n0 ] && bad=0 || bad=$((bad+1)); n0=$n1; echo "$(date +%H:%M) $name stopped early ($n1 there), again"; rm -f ../fin/$dr/*.t.exr ../fin/$dr/*.u.exr; sleep 5
  done
done < ../fin/jobs/order; echo QUEUE-END
