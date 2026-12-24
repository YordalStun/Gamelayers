#!/bin/bash
# how far away everything is at each stop (small, quick): only the distance is used
cd "$(dirname "$0")/../forest"; export PYTHONPATH=. FAR=1 AMIN=0
for k in "$@"; do unset HUTONLY; W=1280; S=8; [ $k = 8 ] && { export HUTONLY=1; W=3840; S=4; }; [ -s ../fin/z/$k.exr ] && continue; MODE=plate$k nice -n 6 ./bvenv/bin/python -u ../fin/fin.py $W ../fin/z $k:$S 2>&1 | grep -E "^done|Error|Killed|line"; done; echo DEPTH-END
