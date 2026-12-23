#!/bin/bash
# first the welcome picture with the hut in it, then the queue goes on
cd "$(dirname "$0")/../forest"; echo 1000 > /proc/self/oom_score_adj; export PYTHONPATH=.
for i in 1 2; do [ -s ../setup/plate4h.exr ] || SPP=48 OUTF=plate4h.exr ./bvenv/bin/python -u platehut.py plate 2>&1 | grep --line-buffered -E "^done|Error" | grep --line-buffered -v CUEW; done
exec ../fin/chain.sh
