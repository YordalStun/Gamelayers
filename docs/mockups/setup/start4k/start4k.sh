#!/bin/bash
# start4k.sh: waits for the 4K forest, then puts the 4K frames together as their leaves come in (one leaf worker only: a second one would not fit in memory)
cd "$(dirname "$0")"; until [ -f plate4.exr ]; do sleep 5; done; sleep 3
for t in 1 2 3 4 5 6; do ../forest/bvenv/bin/python -u open4.py run 0 239 >> open4.log 2>&1; tail -1 open4.log | grep -q PUT-TOGETHER && break; sleep 10; done; echo "frames together: $(ls fk/[0-9]*.jpg | wc -l) of 240"
