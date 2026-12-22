#!/bin/bash
# start4k.sh: waits for the 4K forest, then runs a second leaf worker from the other end and puts finished frames together as they come in
cd "$(dirname "$0")"; until [ -f plate4.exr ]; do sleep 5; done; sleep 5; ./lkrun.sh back > lkback.log 2>&1 &
cd "$(dirname "$0")"; until [ -f plate4.exr ]; do sleep 5; done
for t in 1 2 3 4 5 6; do nice -n 2 ../forest/bvenv/bin/python -u open4.py run 0 239 >> open4.log 2>&1; tail -1 open4.log | grep -q PUT-TOGETHER && break; sleep 10; done; echo "frames together: $(ls fk/[0-9]*.jpg | wc -l) of 240"
