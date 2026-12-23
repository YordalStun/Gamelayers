#!/bin/bash
# the stops in full draft size, the door opening, and looking up. waits for the walk (memory).   run2.sh
cd "$(dirname "$0")/../forest"; export PYTHONPATH=.; PY=./bvenv/bin/python; g(){ grep --line-buffered -E "^done|Error"; }
until [ -f ../hut/A_DONE ]; do sleep 3; done
$PY ../hut/hutr.py 1280 20 ../hut/s ../hut/walk2.npy 589,625,380 2>&1 | g
DOOR=0 $PY ../hut/hutr.py 1280 20 ../hut/sc ../hut/walk2.npy 380,322,264 2>&1 | g
CROP=.38,.74,.06,.62 DOORS=$(cat ../hut/doors.txt) $PY ../hut/hutr.py 1280 16 ../hut/d ../hut/walk2.npy 380 2>&1 | g
DOOR=0 $PY ../hut/hutr.py 960 11 ../hut/n ../hut/walk2.npy 626,627,628,629,630,631,632,633,634 2>&1 | g; echo STOPS
