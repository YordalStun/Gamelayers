#!/bin/bash
# lkrun.sh <fwd|back>: the opening's leaves in 4K, one real picture for every video frame. Two workers walk the list from both ends; finished ones are skipped, a worker that stops early starts again.
cd "$(dirname "$0")/../forest"; [ "$1" = fwd ] && O=($(seq 30 187) $(seq 0 29)) || O=($(seq 29 -1 0) $(seq 187 -1 30)); export LVDIR=lk
for try in 1 2 3 4 5 6; do ./bvenv/bin/python -u leafr4.py 4 $(IFS=,; echo "${O[*]}") 2>&1 | grep --line-buffered -E "^done|LEAVES|Error" >> ../setup/lkrun-$1.log; tail -1 ../setup/lkrun-$1.log | grep -q LEAVES && break; sleep 5; done; echo "finished $1: $(ls ../setup/lk/*.exr | grep -vc '\.t\.') of 188"
