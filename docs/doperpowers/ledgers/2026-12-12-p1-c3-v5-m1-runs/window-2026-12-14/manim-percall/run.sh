#!/bin/bash
# 5 runs per scene in each mode, one process each; waits for load < 48 and 40 GB free before each run.
cd "$(dirname "$0")"
PY=$HOME/c1/c3-v10-suspension/env/bin/python
rm -f percall.jsonl
echo "start $(date -u) load $(cut -d' ' -f1-3 /proc/loadavg)" > percall.start
for i in 1 2 3 4 5; do
  for s in spin_10s_60 spin_60s_60 spin20_10s_60 compile_heavy form_no_dt_shift form_no_dt_shift_unfrozen form_rotate_about form_scale_breathe form_spin_under_play; do
    for m in pass fn; do
      while :; do l=$(cut -d" " -f1 /proc/loadavg); g=$(df -BG --output=avail $HOME | tail -1 | tr -dc 0-9); awk -v l=$l -v g=$g "BEGIN{exit !(l<48 && g>=40)}" && break; sleep 30; done
      echo "$s $m $i load $l" >> percall.loads
      OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1 nice -n 10 $PY -I -B percall.py $s $m percall.jsonl 2>> percall.err
    done
  done
done
echo "exit 0 $(date -u) load $(cut -d' ' -f1-3 /proc/loadavg)" > percall.done
