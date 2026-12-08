#!/usr/bin/env bash
# C3 V1 M2: a read as a kernel leaf against a time leaf, per frame through the snapshot
# producer (`pld-ir keys`), interleaved, each run under the machine's measurement lock
# with the load average beside it. Run from the checkout root inside tools/env, after a
# release build of pld-ir. Writes leaf.jsonl into <out>.
#   perf/workloads/read_leaf/run.sh <out> [frames 300] [runs 9] [surfaces 200]
set -euo pipefail
out="${1:?usage: run.sh <out> [frames] [runs] [surfaces]}"; F="${2:-300}"; R="${3:-9}"; N="${4:-200}"
bin=build/release/cpp/ir/pld-ir
mkdir -p "$out"
PYTHONPATH=python python3 perf/workloads/read_leaf/leaf.py "$out" "$N"
for v in time read; do "$bin" build "$out/leaf-$v.wire" -o "$out/leaf-$v.pldn" >/dev/null; done
if [ "$(uname -s)" = Darwin ]; then lock=("$HOME/locks/measure"); else lock=(flock "$HOME/locks/measure"); fi
load() { if [ -r /proc/loadavg ]; then cut -d' ' -f1-3 /proc/loadavg; else sysctl -n vm.loadavg | tr -d '{}' | xargs; fi; }
for r in $(seq 1 "$R"); do
  for v in time read; do
    t=$("${lock[@]}" python3 -c '
import subprocess, sys, time
t0 = time.perf_counter()
subprocess.run(sys.argv[1:], check=True, stdout=subprocess.DEVNULL)
print(time.perf_counter() - t0)' "$bin" keys "$out/leaf-$v.pldn" --frames 0:"$F")
    echo "{\"host\":\"$(uname -s)\",\"leaf\":\"$v\",\"run\":$r,\"surfaces\":$N,\"frames\":$F,\"us_per_frame\":$(python3 -c "print(round($t * 1e6 / $F, 1))"),\"load\":\"$(load)\"}" | tee -a "$out/leaf.jsonl"
  done
done
