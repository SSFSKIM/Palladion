#!/bin/bash
# Timed matrix of the zero-copy encode spike. Validation off. Every configuration is one process holding the machine's
# measurement lock (when LOCK is set) for its few seconds; within it the first repeat is discarded and frames 0-7 of
# every repeat are excluded from the per-stage spreads.
# Usage: LOCK=~/.local/share/palladion-spikes/measure timing.sh <s3enc> <shader-dir> <w3d.bin> <results-dir> [cheap|w3d|all] [sizes]
S3ENC=$1; SH=$2; LIST=$3; OUT=$4; WHICH=${5:-all}; SIZES=${6:-"1920x1080 3840x2160"}
mkdir -p "$OUT"
# Path lists: each entry is a --path value, options joined with ':'. EXTRA=0 skips the f16-intermediate and no-encode rows.
CHEAP_PATHS=${CHEAP_PATHS:-"readback bgra bgra:--compressed yuv8 yuv8:--compressed yuv10 rgbaf16"}
W3D_PATHS=${W3D_PATHS:-$CHEAP_PATHS}
EXTRA=${EXTRA:-1}
LOG="$OUT/timing.log"; JSON="$OUT/timing.jsonl"
one() {   # tag args...
  local tag=$1; shift
  echo "### $tag :: $*" >> "$LOG"
  $LOCK "$S3ENC" run --shader-dir "$SH" --list "$LIST" --no-validation --json "$JSON" --tag "$tag" "$@" 2>&1 | grep -vE "^  (encoder pixel|pool) attributes" >> "$LOG"
}
for size in $SIZES; do
  if [ "$WHICH" = all ] || [ "$WHICH" = cheap ]; then
    if [ $size = 1920x1080 ]; then n=240; else n=120; fi
    for p in $CHEAP_PATHS; do
      p=${p//:/ }
      one cheap --size $size --source cheap --frames $n --reps 4 --path $p --handoff sync
      one cheap --size $size --source cheap --frames $n --reps 4 --path $p --handoff async --depth 3
      [ $EXTRA = 1 ] && one cheap --size $size --source cheap --frames $n --reps 4 --path $p --handoff async --depth 3 --no-encode
      [ $EXTRA = 1 ] && one cheap --size $size --source cheap --frames $n --reps 4 --path $p --handoff sync --no-encode
    done
  fi
  if [ "$WHICH" = all ] || [ "$WHICH" = w3d ]; then
    if [ $size = 1920x1080 ]; then n=120; else n=48; fi
    for p in $W3D_PATHS; do
      p=${p//:/ }
      one w3d --size $size --source w3d --frames $n --reps 4 --path $p --handoff sync
      one w3d --size $size --source w3d --frames $n --reps 4 --path $p --handoff async --depth 3
    done
    if [ $EXTRA = 1 ]; then
    one w3d --size $size --source w3d --frames $n --reps 4 --path yuv10 --inter f16 --handoff sync
    one w3d --size $size --source w3d --frames $n --reps 4 --path yuv10 --inter f16 --handoff async --depth 3
    one w3d --size $size --source w3d --frames $n --reps 4 --path readback --handoff async --depth 3 --no-encode
    one w3d --size $size --source w3d --frames $n --reps 4 --path bgra --handoff async --depth 3 --no-encode
    fi
  fi
done
# Encoder-bound throughput with two sessions at once (two processes, each its own session), against one.
if [ "$WHICH" = all ] || [ "$WHICH" = parallel ]; then
  for size in $SIZES; do
    if [ $size = 1920x1080 ]; then n=480; else n=180; fi
    for p in bgra yuv8; do
      echo "### parallel2 :: --size $size --path $p (two processes)" >> "$LOG"
      $LOCK bash -c "for i in 1 2; do \"$S3ENC\" run --shader-dir \"$SH\" --list \"$LIST\" --no-validation --size $size --source cheap --frames $n --reps 2 --path $p --handoff async --depth 3 --tag parallel2 --json \"$JSON\" > \"$OUT/par\$i.log\" 2>&1 & done; wait"
      grep -h "^rep\|^SUMMARY" "$OUT/par1.log" "$OUT/par2.log" >> "$LOG"
    done
  done
fi
grep -E "^###|^SUMMARY|^  [a-z]|RUN FAILED" "$LOG" > "$OUT/timing.summary"
