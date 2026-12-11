#!/usr/bin/env bash
# C0+'s timed batch (the CPU control): run by the lead in a window it requested.
# From the checkout root, inside tools/env:
#   L4:   tools/on l4 --no-sync 'spikes/tier0n/cpu/timed.sh <data dir> <out.jsonl> <commit>'
#   mini: the same through tools/on mini; the upload variants are Vulkan-only and are skipped there
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token
# (Linux: the kernel's boot id; macOS: kern.boottime) and the commit (the third argument: tools/on records only
# "worktree" for a sync). Binaries: build/release/bin/{pld-tier0-gpu,
# tier0n-cpu-bench, tier0n-cpu-upload, tier0n-cpu-frames}, built from this commit.
#
# What it records (BRIEF-COMMON's JSON lines, one per row):
#   1 production as built: pld-tier0-gpu replay (hybrid64, wide tiles 64): CPU strip time, GPU resolve at a
#     sustained clock, pipelined rate through production's RHI (writeBuffer)
#   2 per-stage CPU: production's builder with stage timers against C0+'s builder (equality checked), 1/8/all
#   3 upload variants (L4), C0+'s builder: staging (production's packing + copy), host memory, device-local
#     host-visible (ReBAR) and the transfer queue; heaps listed
#   4 frame classes with coverage reuse: nothing changed, paint only, geometry changed; production's builder
#     and C0+'s behind the cache, resident path hashes, and C0+'s with every path rehashed each frame
#   5 a few shapes moving (*-move): production's rebuild, C0+'s whole-section cache, C0+'s per-row cache
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
commit="${3:-$(cat .pld-sync-commit 2>/dev/null || echo unknown)}"
if [[ "${CPU_TIMED_INNER:-}" != 1 ]]; then
  CPU_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out" "$commit"
fi
bin=build/release/bin
if [[ "$(uname -s)" == Darwin ]]; then
  token=$(sysctl -n kern.boottime | sed 's/[^0-9]*\([0-9]*\).*/\1/')
  full=$(sysctl -n hw.ncpu)
else
  token=$(cat /proc/sys/kernel/random/boot_id)
  full=$(nproc)
  nvidia-smi --query-gpu=name,driver_version,clocks.sm,clocks.max.sm,temperature.gpu --format=csv,noheader >&2 || true
fi
uptime >&2

# Every JSON line gets ws, section, commit and token; other lines go to stderr.
tag() {
  python3 -c '
import json, sys
sec, commit, token = sys.argv[1:4]
for l in sys.stdin:
    l = l.strip()
    if not l.startswith("{"):
        print(l, file=sys.stderr); continue
    j = json.loads(l)
    j.setdefault("ws", "cpu"); j["section"] = sec; j["commit"] = commit; j["uptime_token"] = token
    print(json.dumps(j), flush=True)
' "$1" "$commit" "$token" | tee -a "$out"
}

# Thread counts: all threads everywhere; 1 and 8 as well in the per-stage rows (section 2) at 1080p, where they show
# how much of each builder's time parallelism removes. Workloads: W-math and W-illus-flat at 1080p and 4K, S-60k at
# 1080p (the mini: W-math and W-illus-flat only).
if [[ "$(uname -s)" == Darwin ]]; then
  ws=("W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2")
else
  ws=("W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2" "S-60k 1")
fi
t0=$(date +%s)
mark() { echo "timed.sh: $1 at +$(( $(date +%s) - t0 )) s" >&2; }

# 1 production as built, end to end through its RHI: strip build, writeBuffer upload, resolve, pipelined rate
for w in "${ws[@]}"; do
  set -- $w
  "$bin/pld-tier0-gpu" replay "$data/$1.pdl" --scales "$2" --modes hybrid64 --widths 64 --threads "$full" \
    --slots 3 --sustain 20 --samples 12 2>&1 | tag "production-as-built $1"
done
mark "1 production as built"

# 2 per-stage CPU, production's builder (stage timers) and C0+'s, equality checked on every frame timed
for w in "${ws[@]}"; do
  set -- $w
  case "$1" in W-math) every=4 ;; S-60k) every=2 ;; *) every=8 ;; esac
  threads="$full"
  [[ "$2" == 1 ]] && threads="1,8,$full"
  "$bin/tier0n-cpu-bench" "$data/$1.pdl" --name "$1" --scales "$2" --threads "$threads" --every "$every" --repeat 3 \
    --builders prof,fast --check 2>&1 | tag stages
done
mark "2 stages"

# 3 upload variants with production's resolve shader (Vulkan; once, all threads, C0+'s builder): staging is
# production's packing and copy; host, rebar and transfer are written in place by the builder (its sink).
# Production's own end to end (its builder, packing and RHI upload) is section 1. S-60k's delivery (32 MB) is
# W-illus-flat 1080p's size, so it is not repeated here.
if [[ -x "$bin/tier0n-cpu-upload" ]]; then
  for w in "W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2"; do
    set -- $w
    "$bin/tier0n-cpu-upload" "$data/$1.pdl" --name "$1" --scale "$2" --threads "$full" --samples 4 --reps 4 \
      --variants staging,host,rebar,transfer --builder fast --commit "$commit" --token "$token" 2>&1 | tag upload
  done
  mark "3 upload"
fi

# 4 the three frame classes behind the coverage cache (nothing: one frame repeated; paint: the *-paint companion;
# geometry: the workload as captured): production's builder and C0+'s with resident path hashes, and C0+'s with
# every path rehashed each frame
for w in "${ws[@]}"; do
  set -- $w
  for b in --production "" --content; do
    "$bin/tier0n-cpu-frames" classes "$data/$1.pdl" "$data/$1-paint.pdl" --scale "$2" $b --threads "$full" \
      --repeat 12 2>&1 | tag classes
  done
done
mark "4 classes"

# 5 a few shapes moving while the rest stand still (the owner's usual change): on the -move workloads, frame by
# frame in order (the first primes), production's rebuild (its whole-section cache never hits: every frame's
# geometry changes), C0+'s builder behind the whole-section cache (a rebuild here), and C0+'s per-row cache;
# per frame CPU ms, rows rebuilt and the bytes the rebuilt rows and the paints hold, every frame checked
# against a fresh production build in a second pass
for w in "W-math-move 1" "W-illus-flat-move 1" "W-illus-flat-move 2" "S-60k-move 1"; do
  set -- $w
  [[ -f "$data/$1.pdl" ]] || { echo "timed.sh: $1.pdl missing" >&2; continue; }
  for b in --production "" --rows; do
    "$bin/tier0n-cpu-frames" classes "$data/$1.pdl" "$data/$1.pdl" --scale "$2" $b --threads "$full" 2>&1 | tag move
  done
done
mark "5 move"
uptime >&2
