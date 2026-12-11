#!/bin/bash
# Untimed correctness battery of vtceil (any Apple Silicon Mac, inside tools/env): probe, every codec with --verify,
# 1/2/4 sessions in both chunk modes, the induced order failure (must fail), 1080p and 4K, a looped 1-frame clip, two
# concurrent processes, and the surface-ring probe (ring.txt). Results: $OUT/selftest.jsonl, a summary on stdout.
#   spikes/encodeceiling/vt/selftest.sh [quick|ring]   (quick: battery only; ring: probe, reordering rows, ring, pair)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
D=~/.local/share/palladion-encodeceiling
OUT=$D/out/selftest; mkdir -p "$OUT" "$D/src"
R=$OUT/selftest.jsonl; : > "$R"
"$HERE/build.sh" || exit 1
V="$HERE/build/vtceil"
FF=$(command -v ffmpeg || echo /opt/homebrew/bin/ffmpeg)
for s in 1920x1080 3840x2160; do
  f=$D/src/testsrc2-$s-120.yuv
  [ -f "$f" ] || "$FF" -v error -f lavfi -i testsrc2=size=$s:rate=60 -frames:v 120 -pix_fmt yuv420p -f rawvideo "$f"
done
S1=$D/src/testsrc2-1920x1080-120.yuv; S4=$D/src/testsrc2-3840x2160-120.yuv
"$V" probe --json "$OUT/probe.jsonl" > "$OUT/probe.txt" 2>&1; echo "probe: exit $?"; cat "$OUT/probe.txt"
pass=0; fail=0
one() {  # expect(ok|fail) tag args...
  local want=$1 tag=$2; shift 2
  rm -rf "$OUT/$tag"
  "$V" run "$@" --out "$OUT/$tag" --verify --tag "$tag" --json "$R" > "$OUT/$tag.log" 2>&1
  local rc=$?
  local got=$([ $rc = 0 ] && echo ok || echo fail)
  if [ "$got" = "$want" ]; then pass=$((pass+1)); m=PASS; else fail=$((fail+1)); m=UNEXPECTED; fi
  echo "$m $tag (exit $rc, wanted $want): $(tail -1 "$OUT/$tag.log" | cut -c1-200)"
}
A="--src $S1 --size 1920x1080 --loops 1"
B="--src $S4 --size 3840x2160 --loops 1"
if [ "${1:-}" = ring ]; then
one ok   hevc-reorder-s2    $A --codec hevc --reorder 1 --sessions 2 --chunk 60
one ok   hevc-base-none     $A --codec hevc --base none --sessions 2 --chunk 60
one fail hevc-reorder-swap  $A --codec hevc --reorder 1 --test-swap
else
one ok   hevc-s1            $A --codec hevc
one ok   hevc-s2            $A --codec hevc --sessions 2 --chunk 30
one ok   hevc-s4            $A --codec hevc --sessions 4 --chunk 30
one ok   hevc-s2-fresh      $A --codec hevc --sessions 2 --chunk 30 --chunk-mode fresh
one ok   hevc-s4-fresh      $A --codec hevc --sessions 4 --chunk 30 --chunk-mode fresh
one fail hevc-swap          $A --codec hevc --sessions 2 --chunk 30 --test-swap
one ok   hevc-reorder-s2    $A --codec hevc --reorder 1 --sessions 2 --chunk 60
one ok   hevc-speed-rt      $A --codec hevc --speed 1 --realtime 1 --sessions 2 --chunk 60
one ok   hevc-mov           $A --codec hevc --container mov --sessions 2 --chunk 60
one ok   hevc-writeall      $A --codec hevc --sessions 2 --chunk 60 --write all --loops 2
one ok   hevc-1frame-clip   --src $S1 --size 1920x1080 --frames 1 --clip 120 --chunk 60 --codec hevc --loops 1
one ok   hevc-1frame        --src $S1 --size 1920x1080 --frames 1 --codec hevc --loops 30
one ok   h264-s1            $A --codec h264
one ok   h264-s2            $A --codec h264 --sessions 2 --chunk 30
one fail h264-swap          $A --codec h264 --test-swap
for c in prores422proxy prores422lt prores422 prores422hq prores4444 prores4444xq; do one ok $c-s1 $A --codec $c; done
one ok   prores422hq-s2     $A --codec prores422hq --sessions 2 --chunk 30
one fail prores422-swap     $A --codec prores422 --test-swap
one ok   hevc-4k-s2         $B --codec hevc --sessions 2 --chunk 60
one ok   h264-4k            $B --codec h264
one ok   prores422hq-4k     $B --codec prores422hq --sessions 2 --chunk 60
one ok   prores4444-4k      $B --codec prores4444 --frames 30 --clip 60
fi
echo "battery: $pass as expected, $fail unexpected"; [ "${1:-}" = quick ] && python3 "$HERE/summary.py" "$R"
if [ "${1:-}" != quick ]; then
  python3 "$HERE/matrix.py" "$HERE/ring.txt" "$OUT/ring.jsonl" --no-lock --no-build --gap 0 > "$OUT/ring.out" 2> "$OUT/ring.err"
  echo "ring: exit $? ($OUT/ring.jsonl)"
  python3 "$HERE/matrix.py" /dev/stdin "$OUT/par.jsonl" --no-lock --no-build --gap 0 --start-delay 8 > "$OUT/par.out" 2>&1 <<PAR
par-hevc+prores: --src $S1 --size 1920x1080 --codec hevc --duration 5 ;; --src $S1 --size 1920x1080 --codec prores422hq --duration 5
PAR
  echo "parallel: exit $? ($OUT/par.jsonl)"
  python3 "$HERE/summary.py" "$R" "$OUT/ring.jsonl" "$OUT/par.jsonl"
fi
