#!/bin/bash
echo 1000 > /proc/self/oom_score_adj 2>/dev/null
# go.sh [first] : works through jobs/order; finished pictures are skipped, a renderer that stops early starts again
cd "$(dirname "$0")/../forest"; export PYTHONPATH=.; echo 6 > /proc/self/autogroup 2>/dev/null
while read -r name dr mode ex; do
  [ -n "$1" ] && case " $1 " in *" $name "*) ;; *) continue;; esac
  for try in 1 2 3 4; do OPEN= TAG=; [ "$ex" = OPEN ] && export OPEN=1 TAG=o || unset OPEN TAG
    MODE=$mode ./bvenv/bin/python -u ../fin/fin.py 3840 ../fin/$dr @../fin/jobs/$name 2>&1 | grep --line-buffered -E "^done|ALLDONE|Error|Killed" | grep --line-buffered -v CUEW > ../fin/jobs/$name.log.$try
    tail -1 ../fin/jobs/$name.log.$try | grep -q ALLDONE && { echo "$(date +%H:%M) $name finished"; break; }; echo "$(date +%H:%M) $name stopped early, again"; sleep 5; done
done < ../fin/jobs/order; echo QUEUE-END
