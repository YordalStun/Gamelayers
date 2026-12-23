#!/bin/bash
# all pictures of the walk, coarse first; two at a time (memory). skips what's there.   run.sh <a|b>
cd "$(dirname "$0")/../forest"; export PYTHONPATH=.; PY=./bvenv/bin/python
if [ $1 = a ]; then DOOR=0 $PY ../hut/hutr.py 960 16 ../hut/c ../hut/walk2.npy $(cat ../hut/oc.txt) 2>&1 | grep --line-buffered -E "^done|Error"; $PY ../hut/hutr.py 960 16 ../hut/o ../hut/walk2.npy $(cat ../hut/oa.txt) 2>&1 | grep --line-buffered -E "^done|Error"
else $PY ../hut/hutr.py 960 16 ../hut/o ../hut/walk2.npy $(cat ../hut/ob.txt) 2>&1 | grep --line-buffered -E "^done|Error"; fi; echo "PART $1 DONE"
