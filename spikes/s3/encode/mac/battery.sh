#!/bin/bash
# Correctness battery of the zero-copy encode spike, under the Metal debug layer: every path, both sources, both sizes,
# both hand-off modes, surfaces checked against the CPU reference where the CPU can read them, the stream decoded and
# compared frame by frame; then the two negative controls, which must FAIL.
# Usage: battery.sh <s3enc> <shader-dir> <w3d.bin> <scratch-dir>
S3ENC=$1; SH=$2; LIST=$3; OUT=$4
mkdir -p "$OUT"
export MTL_DEBUG_LAYER=1
pass=0; fail=0
run() {   # expect(PASS|FAIL|ANY) args...   ANY: a race whose outcome depends on timing
  local expect=$1; shift
  local log; log=$("$S3ENC" run --shader-dir "$SH" --list "$LIST" --out "$OUT/b.hevc" --verify "$@" 2>&1)
  local rc=$?
  local got=PASS; [ $rc -ne 0 ] && got=FAIL
  local v; v=$(echo "$log" | grep -E "^VERIFY|SURFACE CHECK|^errors=" | sed -E 's/decodedHash=[0-9a-f]+ //; s/ \| frames nearer a neighbour in some band=/ | torn-or-neighbour frames=/' | tr '\n' ' ')
  local e; e=$(echo "$log" | grep -cE "\[metal4\]|validation|Validation Error|failed assertion")
  if [ "$got" = "$expect" ] || [ "$expect" = ANY ]; then pass=$((pass+1)); tag=ok; else fail=$((fail+1)); tag=UNEXPECTED; fi
  echo "[$tag expect=$expect got=$got backendMsgs=$e] $* :: $v"
  [ "$tag" = UNEXPECTED ] && echo "$log" | tail -15
  rm -f "$OUT/b.hevc"
}
for size in 1920x1080 3840x2160; do
  if [ $size = 1920x1080 ]; then nc=60; nw=24; else nc=16; nw=8; fi
  for h in "sync" "async --depth 3"; do
    for p in readback bgra yuv8 yuv10; do
      run PASS --size $size --source cheap --path $p --frames $nc --handoff $h --check-surface
    done
    for p in bgra yuv8; do
      run PASS --size $size --source cheap --path $p --frames $nc --handoff $h --compressed
    done
    for p in readback bgra yuv8 yuv10; do
      if [ "$h" = sync ]; then run PASS --size $size --source w3d --first 50 --path $p --frames $nw --handoff sync --check-surface
      else run PASS --size $size --source w3d --first 50 --path $p --frames $nw --handoff $h; fi
    done
  done
done
# Half-float RGBA surface (HEVC Main10, the encoder converts), and a pool of our own instead of the session's.
run PASS --source cheap --path rgbaf16 --frames 60
run PASS --source w3d --first 50 --path rgbaf16 --frames 24 --handoff async --depth 3
run PASS --source cheap --path bgra --frames 60 --pool own --check-surface
run PASS --source cheap --path yuv8 --frames 60 --pool own --check-surface
# Negative controls: the hand-off before the GPU completed, and surfaces reused before the encoder released them.
run FAIL --source w3d --path bgra --frames 60 --unsafe-early
run ANY --source w3d --path yuv8 --frames 60 --unsafe-early   # the encoder reads 420v surfaces late: the race is seldom caught
run FAIL --source cheap --path bgra --frames 60 --unsafe-ring 2
run FAIL --source cheap --path yuv8 --frames 60 --unsafe-ring 4
echo "BATTERY: $pass as expected, $fail unexpected"
