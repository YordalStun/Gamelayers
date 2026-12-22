#!/bin/bash
# everything for the review page, in order; safe to run again
cd "$(dirname "$0")"; PY=./bvenv/bin/python; export NUMBA_NUM_THREADS=1
until grep -q "loop crew" t/loops.log; do sleep 3; done
$PY screens.py lib game match crew set
(cd ../forest; for k in splash badge quad penta ace; do [ -f ../sea/out/$k.mp4 ] || ./bvenv/bin/python ../sea/extras_sea.py $k; echo "extra $k"; done)
for n in lib_set lib_game game_match lib_crew game_crew match_crew crew_match game_set match_set crew_set; do
  [ -f out/$n.mp4 ] && continue; for p in 0 1 2 3; do $PY moves.py run $n $p/4 & done; wait
  ffmpeg -y -v error -framerate 60 -i mvf/$n/%04d.jpg -c:v libx264 -crf 20 -preset medium -pix_fmt yuv420p out/$n.mp4; echo "move $n $(ls mvf/$n | wc -l)"; done; echo ALLSEA
