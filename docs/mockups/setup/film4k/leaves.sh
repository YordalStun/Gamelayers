#!/bin/bash
# the few leaf moments the film didn't reach (stop 3: 9-20, stop 5: 96-104), and some it did, to see behind the leaves
while [ $(free -m | awk 'NR==2{print $7}') -lt 9000 ]; do sleep 5; done; echo 900 > /proc/self/oom_score_adj
cd "$(dirname "$0")/../forest"; export PYTHONPATH=. FAR=1 AMIN=0; SP=${SP:-4}
for k in ${*:-3 5}; do [ $k = 3 ] && P="21 70 9 10 11 12 13 14 15 16 17 18 19 20" || P="105 35 96 97 98 99 100 101 102 103 104"; J=; for p in $P; do J="$J $p:$SP"; done; mkdir -p ../fin/l$k; MODE=leaf$k nice -n 6 ./bvenv/bin/python -u ../fin/fin.py 3840 ../fin/l$k $J 2>&1 | grep -E "^done|Error|Killed|line"; done; echo LEAVES-END
