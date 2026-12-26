#!/bin/bash
# still.sh <width> <spp> <dir> <i,i,...>
cd "$(dirname "$0")/../forest"; echo -5 > /proc/self/autogroup; export WIDE=1; exec ./bvenv/bin/python -u walkr.py $1 $2 ../setup/$3 ../setup/walk.npy $4 2>&1 | grep --line-buffered -E "^done|^hidden|WALKED|Error"
