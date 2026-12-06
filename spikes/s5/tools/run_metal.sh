#!/usr/bin/env bash
# Timed Metal runs (S5 protocol). Usage: tools/run_metal.sh <outdir> <lock-command>
# Each locked block is short; results are JSON lines.
set -u
OUT=${1:-results/metal}; LOCK=${2:-$HOME/.local/share/palladion-spikes/measure}
BIN=./out/s5_metal; mkdir -p "$OUT"
EXPRS=$(seq -f "E%02g" 1 20)
# Cold: one never-seen edit in a fresh process (device opened first; toolchain uninitialised).
for P in slang direct interp; do
  $LOCK bash -c "for r in 1 2 3; do for e in $(echo $EXPRS); do $BIN --mode cold --paths $P --expr \$e 2>/dev/null | grep '\"edit\"'; done; done" >> "$OUT/cold.jsonl"
done
# Warm: never-seen edits in a primed process, 5 passes over the 20 expressions.
$LOCK $BIN --mode warm --paths slang,direct,interp,hoist,hoist-constedit --reps 5 --prime 1 2>/dev/null | grep '"edit"' >> "$OUT/warm.jsonl"
# Metal compile API comparison: legacy MTLDevice newLibraryWithSource vs MTL4Compiler (direct path).
$LOCK $BIN --mode warm --paths direct --reps 3 --prime 1 --metal-api legacy 2>/dev/null | grep '"edit"' | sed 's/"path":"direct"/"path":"direct-legacyapi"/' >> "$OUT/warm.jsonl"
# Steady-state frame cost: 2^20 samples, 30 timed dispatches each.
$LOCK $BIN --mode frame --paths slang,direct,interp,hoist --reps 30 2>/dev/null | grep '"frame"' >> "$OUT/frame.jsonl"
# Many pipelines at once (a scene's first build): 20 never-seen direct pipelines on 1/2/4/8 threads.
$LOCK $BIN --mode batch --reps 3 2>/dev/null | grep '"batch"' >> "$OUT/batch.jsonl"
