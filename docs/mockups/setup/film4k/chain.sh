#!/bin/bash
# after the test: straight into the queue. Only one queue at a time.
cd "$(dirname "$0")"; exec 9>queue.lock; flock -n 9 || { echo "queue already running"; exit 0; }
while pgrep -f fin/test1.sh >/dev/null; do sleep 5; done; cat test1.log | grep -E "^done|ALLDONE"
[ -n "$(ls w/*.exr 2>/dev/null)" ] || { echo "TEST MADE NO PICTURE: queue not started"; exit 1; }
echo "$(date +%T) queue starts"; ./go.sh
