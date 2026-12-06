#!/usr/bin/env bash
# Interpreter rows after the rematerializing tape compiler, and the expression-size probe.
# Usage: tools/run_v2.sh <bin> <outdir> <lock command...>
set -u
BIN=$1; OUT=$2; shift 2; LOCK="$*"; mkdir -p "$OUT"
EXPRS=$(seq -f "E%02g" 1 20); SCALE=10,50,200,500,1000
$BIN --mode correctness --paths interp 2>/dev/null | grep '"event":"edit"' > "$OUT/correctness-interp-v2.jsonl"
$LOCK bash -c "for r in 1 2 3; do for e in $(echo $EXPRS); do $BIN --mode cold --paths interp --expr \$e 2>/dev/null | grep '\"edit\"'; done; done" > "$OUT/cold-interp-v2.jsonl"
$LOCK $BIN --mode warm --paths interp --reps 5 --prime 1 2>/dev/null | grep '"event":"edit"' > "$OUT/warm-interp-v2.jsonl"
$LOCK $BIN --mode frame --paths interp --reps 30 2>/dev/null | grep '"event":"frame"' > "$OUT/frame-interp-v2.jsonl"
$BIN --mode correctness --paths interp --scale $SCALE 2>/dev/null | grep '"event":"edit"' > "$OUT/scale-correctness.jsonl"
for P in interp direct slang; do
  $LOCK $BIN --mode warm --paths $P --scale $SCALE --reps 2 --prime 1 2>/dev/null | grep '"event":"edit"' >> "$OUT/scale-warm.jsonl"
done
$LOCK $BIN --mode frame --paths direct,interp --scale $SCALE --reps 30 2>/dev/null | grep '"event":"frame"' > "$OUT/scale-frame.jsonl"
