#!/bin/bash
# The whole encode measurement on one host: setup, build, correctness (validation on, every output decoded and compared),
# then the timed matrix under the machine's measurement lock. Run through tools/l4.sh, which syncs and builds:
#   S3_L4_HOST=<host> S3_L4_DIR=<dir> spikes/s3/tools/l4.sh "src/encode/linux/run_all.sh"
# Writes ~/<dir>/runs/<host>-<UTC time>/{stats.jsonl,summary.log}: one JSON object per s3enc run (RESULT fields, the
# VERIFY verdicts of correctness runs), and every result line of the session. ONLY=correctness|timing runs one half.
set -o pipefail
D="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$D"
src/encode/linux/setup.sh || exit 1
cmake -S src -B build -G Ninja -DCMAKE_CXX_COMPILER=g++-14 -DS3_METAL=OFF > cmake.log 2>&1 || { echo "cmake failed (see $D/cmake.log)"; exit 1; }
ninja -C build > ninja.log 2>&1 || { grep -E 'error|FAILED' ninja.log | head -20; echo "build failed (see $D/ninja.log)"; exit 1; }
[ -x build/encode/linux/s3enc ] || { echo "s3enc did not build"; exit 1; }
OUT="$D/runs/$(hostname)-$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p "$OUT"
cd "$OUT"
export STATS="$OUT/stats.jsonl"
LOG="$OUT/summary.log"
B=$D/src/encode/linux
say() { echo "$@" | tee -a "$LOG"; }
say "== $(hostname) $(nvidia-smi --query-gpu=name,driver_version --format=csv,noheader) $(date -u)"
if [ "${ONLY:-}" != timing ]; then
  say "== correctness: 1080p, every path, both codecs, pre-rendered frames"
  $B/battery.sh 1920x1080 2>&1 | tee -a "$LOG"
  say "== correctness: race test (GPU work delayed ~4 ms behind each submission; zc-nv12:none is expected to FAIL, the others to PASS)"
  EXTRA="--gpu-delay 150" $B/battery.sh 1920x1080 zc-nv12:none,zc-nv12,zc-nv12:semdefault,zc-nv12:cpu hevc 2>&1 | tee -a "$LOG"
  say "== correctness: end to end with the renderer on W-3d"
  SOURCES=w3d FRAMES=30 $B/battery.sh 1920x1080 rb-nv12,zc-nv12,zc-rgba,vv 2>&1 | tee -a "$LOG"
  say "== correctness: 4K"
  FRAMES=30 $B/battery.sh 3840x2160 rb-rgba,rb-nv12,zc-nv12,vv 2>&1 | tee -a "$LOG"
  say "== correctness: concurrent sessions (each its own chunk)"
  for n in 2 4; do SESSIONS=$n FRAMES=30 $B/battery.sh 1920x1080 zc-nv12,vv 2>&1 | tee -a "$LOG"; done
fi
if [ "${ONLY:-}" != correctness ]; then
  say "== timing (validation off, first repeat discarded, each run under flock ~/locks/measure)"
  $B/timing.sh ${BLOCKS:-cheap1080,cheap2160,w3d1080,w3d2160,render1080,render2160,sessions1080,sessions2160,split1080,split2160} 2>&1 | tee -a "$LOG"
fi
say "== done $(date -u): $OUT"
