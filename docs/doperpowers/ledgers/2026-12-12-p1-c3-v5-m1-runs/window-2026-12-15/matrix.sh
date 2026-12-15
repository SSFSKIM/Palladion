#!/bin/bash
# (d)'s per-call figure, interleaved: one tools/measure around the whole matrix.
#   tools/measure ./matrix.sh <d-tree> <B-tree> <base-tree> [rounds]
# Each tree is a bootstrapped checkout (tools/env works in it): (d)'s head, 472b10bdc (B alone),
# bebba4d43. Each row uses its own tree's pld-ir (build/release/cpp/ir/pld-ir), at nice 10. Each row is a fresh process running
# bake.record twice on spin20_10s_60 (cold, then warm), untimed by anything but perf_counter.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
D=$1 B=$2 BASE=$3 ROUNDS=${4:-5}
SCENE=$here/spin20_10s_60.py  # from c3/v5-updater-bake 0de4a0d65, copied beside this script
CALLS=12020
export PALLADION_RUNTIME_DIR=${PALLADION_RUNTIME_DIR:-$(mktemp -d)}
echo "# host $(hostname -s) start $(date -u +%FT%TZ) scene spin20_10s_60 calls $CALLS rounds $ROUNDS"
rev() { cat "$1/.pld-sync-commit" 2>/dev/null | cut -c1-9 || git -C "$1" rev-parse --short HEAD; }
for t in "$D" "$B" "$BASE"; do echo "# tree $t $(rev "$t") pld-ir $t/build/release/cpp/ir/pld-ir"; done
for r in $(seq 1 "$ROUNDS"); do
  for t in "$D" "$B" "$BASE"; do
    load=$(cut -d' ' -f1 /proc/loadavg 2>/dev/null || sysctl -n vm.loadavg | awk '{print $2}')
    out=$(cd "$t" && PALLADION_PLD_IR="$t/build/release/cpp/ir/pld-ir" nice -n 10 tools/env python3 "$here/measure_w.py" time "$SCENE" "$CALLS" 2>&1 | tail -1)
    echo "round $r $(rev "$t") load $load $out"
  done
done
echo "# end $(date -u +%FT%TZ)"
