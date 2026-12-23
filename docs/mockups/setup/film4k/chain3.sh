#!/bin/bash
# the welcome's moving leaves for the first moments of the walk (frames 240 to 251), then the queue goes on
cd "$(dirname "$0")/../forest"; echo 1000 > /proc/self/oom_score_adj; export PYTHONPATH=.; exec 8>../fin/leaf.lock; flock -n 8 || exit 0
for i in 1 2 3; do [ -s ../setup/lk/251.exr ] || LVDIR=lk ./bvenv/bin/python -u leafr4h.py 4 240,241,242,243,244,245,246,247,248,249,250,251 2>&1 | grep --line-buffered -E "done|LEAVES|Error" | grep --line-buffered -v CUEW; done
exec ../fin/chain.sh
