#!/bin/bash
# every page move, most used first; finished pictures are skipped
cd "$(dirname "$0")"
for m in "lib_set r" "lib_game f" "lib_game r" "lib_crew f" "lib_crew r" "game_match f" "game_match r" "lib_set f" "match_set f" "match_set r" "game_set f" "game_set r" "crew_set f" "crew_set r" "game_crew f" "match_crew f" "crew_match f"; do
  for a in 0 1 2 3; do nice -n 8 ./bvenv/bin/python movedump.py $m $a/4 > /dev/null 2>>hqv/move_err.txt & done; wait; n=${m/ /_}; echo "$n $(ls hqv/move/$n/*.json | wc -l) $(date -u +%H:%M)" >> hqv/moves.txt
done; echo ALL-MOVES >> hqv/moves.txt
