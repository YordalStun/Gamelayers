#!/bin/bash
echo 1000 > /proc/self/oom_score_adj; cd "$(dirname "$0")/../forest"; export PYTHONPATH=. HUTONLY=1 TEST=1; ./bvenv/bin/python -u ../fin/fin.py 3840 ../fin/t "$@" 2>&1 | grep --line-buffered -E "^done|^only|Error|line|ALLDONE" | grep --line-buffered -v CUEW
