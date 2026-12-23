#!/bin/bash
# test1.sh <job...>: a few full frames alone, with memory and time
cd "$(dirname "$0")/../forest"; echo 1000 > /proc/self/oom_score_adj; export PYTHONPATH=. MODE=film; (while sleep 3; do echo "$(date +%s) $(free -m | awk 'NR==2{print $3}')"; done > ../fin/mem.log) & M=$!
./bvenv/bin/python -u ../fin/fin.py 3840 ../fin/w "$@" > ../fin/test1.log 2>&1; echo "exit $?"; kill $M; grep -E "^done|ALLDONE" ../fin/test1.log; echo "peak MB $(awk '{print $2}' ../fin/mem.log | sort -n | tail -1)"; echo TEST_END
