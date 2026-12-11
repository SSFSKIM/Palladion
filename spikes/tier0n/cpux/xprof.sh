#!/usr/bin/env bash
# A Time Profiler trace of the executor (macOS, untimed): S-60k 1080p at one thread, kept arm, 12 s; the time-profile
# table exported as XML for a line histogram against a -g object of the same code. From the checkout root:
#   spikes/tier0n/cpux/xprof.sh <data dir> <out dir>
set -euo pipefail
data="${1:?usage: xprof.sh <data dir> <out dir>}"
out="${2:?}"
rm -rf "$out/s60k.trace"
mkdir -p "$out"
xcrun xctrace record --template "Time Profiler" --output "$out/s60k.trace" --time-limit 12s --launch -- \
  "$PWD/build/release/bin/tier0n-cpux" time "$data/S-60k.pdl" --every 1 --scales 1 --threads 1 --repeat 200 \
  --arms kept > "$out/record.log" 2>&1 || true
xcrun xctrace export --input "$out/s60k.trace" \
  --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' > "$out/tp.xml"
echo "xprof: $(wc -c < "$out/tp.xml") bytes" >&2
