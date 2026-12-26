#!/bin/bash
# Deep Sea's page changes for the app, after the forest's; finished pictures are skipped
cd "$(dirname "$0")"; W=${1:-wait}; [ $W = wait ] && while ! grep -q ALL-MOVES ../forest/hqv/moves.txt; do sleep 10; done
for m in "lib_set f" "lib_set r" "lib_game f" "lib_game r" "game_match f" "game_match r" "lib_crew f" "lib_crew r" "game_set f" "game_set r" "match_set f" "match_set r" "crew_set f" "crew_set r" "game_crew f" "game_crew r" "match_crew f" "crew_match f"; do
  for a in 0 1 2 3; do nice -n 8 ./bvenv/bin/python movesapp.py $m $a/4 > /dev/null 2>>mvapp_err.txt & done; wait; n=${m/ /_}; echo "$n $(ls mvapp/$n/*.json | wc -l) $(date -u +%H:%M)" >> mvapp.txt
done; echo ALL-MOVES >> mvapp.txt
