#!/bin/bash
# Draft-quality render, start to finish. For full quality raise the width (900) and samples (40, 32, 14).
set -e
P=./bvenv/bin/python
$P dl.py; $P build.py; $P path.py
mkdir -p pan leafs2
$P render.py shadow 1536
$P render.py plate 1 900 40 plate1.exr
$P render.py plate 0 900 32 plate0.exr
$P leaf.py 288 20 leafs2 1
$P render.py range us.npy 120 236 1 900 14 pan
$P compose.py open 0/1 f_open
$P compose.py close 0/1 f_close
$P compose.py loop 0/1 f_loop
$P final.py
