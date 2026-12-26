#!/bin/bash
# full-quality queue: skips anything already finished, so it can be stopped and started any time.  queue.sh <seconds>
cd "$(dirname "$0")"; export WIDE=1; END=$(( $(date +%s)+$1 )); PY=./bvenv/bin/python; left(){ echo $(( END-$(date +%s) )); }
run(){ l=$(left); [ $l -gt 60 ] || exit 0; timeout -k 5 $l "$@" 2>&1 | grep -E "^done|Error" >> hq/log.txt; }
mkdir -p hq/st hq/mv
for a in lib:0 set:1; do n=${a%:*}; [ -f hq/st/$n.exr ] || { run $PY render_hq.py plate ${a#*:} 2560 48 hq/st/tmp_$n.exr; mv hq/st/tmp_$n.exr hq/st/$n.exr 2>/dev/null; }; done
for a in game=game:0:0 match=match:0:0 crewd=crew:1:0 crewf=crew:1:1; do n=${a%%=*}; [ -f hq/st/$n.exr ] || { run $PY render3.py plate 2560 48 hq/st/tmp_$n.exr=${a#*=}; mv hq/st/tmp_$n.exr hq/st/$n.exr 2>/dev/null; }; done
run $PY render_hq.py range us.npy 81 197 1 1920 16 hq/pan
run $PY render3.py move 1920 16 lib_crew 90 0 90 hq/mv
run $PY render3.py move 1920 16 match_set 87 0 87 hq/mv
run $PY render3.py move 1920 16 lib_game 75 0 75 hq/mv
echo ALLDONE >> hq/log.txt
