#!/bin/bash
# waitfarm.sh [n]: ends when n (1) more queue lines are finished on the L40S, or when the farm stops
n=${1:-1}; q() { ssh -o ConnectTimeout=100 l40s 'cd ~/cin3d; grep -c -- "-> 0 left" farm.log; pgrep -f "^python3 src/farm.py" >/dev/null && echo up || echo DOWN; tail -1 farm.log' 2>/dev/null; }
until b=$(q) && [ -n "$b" ]; do sleep 60; done; b=$(head -1 <<< "$b"); d=0
while true; do sleep 170; s=$(q); c=$(head -1 <<< "$s"); [[ $c =~ ^[0-9]+$ ]] || continue; if grep -q DOWN <<< "$s"; then d=$((d+1)); [ $d -ge 3 ] && { echo "farm down: $s"; exit; }; else d=0; fi; [ $((c-b)) -ge $n ] && { echo "$s"; ssh l40s 'grep -- "-> 0 left" ~/cin3d/farm.log | tail -'$n; exit; }; done
