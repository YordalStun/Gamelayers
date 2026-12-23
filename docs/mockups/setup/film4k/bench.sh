#!/bin/bash
cd "$(dirname "$0")/../forest"; echo 1000 > /proc/self/oom_score_adj; export PYTHONPATH=. MODE=film; ./bvenv/bin/python -u ../fin/bench.py "$@" 2>&1 | grep --line-buffered -E "BENCH|^\{|Error|Render time|Path tracing|Sync|Total" | grep --line-buffered -v CUEW; echo BENCH_END
