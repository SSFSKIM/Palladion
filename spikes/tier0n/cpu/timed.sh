#!/usr/bin/env bash
# C0+'s timed batch (the CPU control): run by the lead in a window it requested.
# From the checkout root, inside tools/env:
#   L4:   tools/on l4 --no-sync 'spikes/tier0n/cpu/timed.sh <data dir> <out.jsonl>'
#   mini: the same through tools/on mini; the upload variants are Vulkan-only and are skipped there
# Holds the measurement lock for the whole batch (one tools/measure call); every line carries the uptime token
# (Linux: the kernel's boot id; macOS: kern.boottime) and the commit. Binaries: build/release/bin/{pld-tier0-gpu,
# tier0n-cpu-bench, tier0n-cpu-upload, tier0n-cpu-frames}, built from this commit.
#
# What it records (BRIEF-COMMON's JSON lines, one per row):
#   1 production as built: pld-tier0-gpu replay (hybrid64, wide tiles 64): CPU strip time, GPU resolve at a
#     sustained clock, pipelined rate through production's RHI (writeBuffer), at 1, 8 and all threads
#   2 per-stage CPU: production's builder with stage timers against C0+'s builder (equality checked), 1/8/all
#   3 upload variants (L4): staging (production's packing + copy) with production's and C0+'s builder; host
#     memory, device-local host-visible (ReBAR) and the transfer queue with C0+'s builder; heaps listed
#   4 frame classes with coverage reuse: nothing changed, paint only, geometry changed; production's builder
#     and C0+'s behind the cache, resident path hashes, and C0+'s with every path rehashed each frame
set -euo pipefail
data="${1:?usage: timed.sh <data dir> <out.jsonl>}"
out="${2:?usage: timed.sh <data dir> <out.jsonl>}"
if [[ "${CPU_TIMED_INNER:-}" != 1 ]]; then
  CPU_TIMED_INNER=1 exec tools/measure "$0" "$data" "$out"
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
commit=$(cat .pld-sync-commit 2>/dev/null || git rev-parse --short HEAD 2>/dev/null || echo unknown)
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

# 1 production as built
for t in 1 8 "$full"; do
  for w in "W-math 1,2" "W-illus-flat 1,2" "S-60k 1"; do
    set -- $w
    "$bin/pld-tier0-gpu" replay "$data/$1.pdl" --scales "$2" --modes hybrid64 --widths 64 --threads "$t" \
      --slots 3 --sustain 20 --samples 12 2>&1 | tag "production-as-built $1 t$t"
  done
done

# 2 per-stage CPU (frames: all of W-math; every 4th of the others, so the single-thread rows stay short)
"$bin/tier0n-cpu-bench" "$data/W-math.pdl" --name W-math --scales 1,2 --threads "1,8,$full" --repeat 3 \
  --builders prof,fast --check 2>&1 | tag stages
"$bin/tier0n-cpu-bench" "$data/W-illus-flat.pdl" --name W-illus-flat --scales 1,2 --threads "1,8,$full" --every 4 \
  --repeat 3 --builders prof,fast --check 2>&1 | tag stages
"$bin/tier0n-cpu-bench" "$data/S-60k.pdl" --name S-60k --scales 1 --threads "1,8,$full" --every 4 --repeat 3 \
  --builders prof,fast --check 2>&1 | tag stages

# 3 upload variants (Vulkan)
if [[ -x "$bin/tier0n-cpu-upload" ]]; then
  for w in "W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2" "S-60k 1"; do
    set -- $w
    "$bin/tier0n-cpu-upload" "$data/$1.pdl" --name "$1" --scale "$2" --threads "$full" --variants staging \
      --builder prod --commit "$commit" --token "$token" 2>&1 | tag upload
    "$bin/tier0n-cpu-upload" "$data/$1.pdl" --name "$1" --scale "$2" --threads "$full" \
      --variants staging,host,rebar,transfer --builder fast --commit "$commit" --token "$token" 2>&1 | tag upload
  done
fi

# 4 frame classes (geometry: the workload as captured; paint: its *-paint companion; nothing: one frame repeated)
for w in "W-math 1" "W-math 2" "W-illus-flat 1" "W-illus-flat 2" "S-60k 1"; do
  set -- $w
  for b in --production "" "--content"; do
    "$bin/tier0n-cpu-frames" classes "$data/$1.pdl" "$data/$1-paint.pdl" --scale "$2" $b --threads "$full" \
      --repeat 12 2>&1 | tag classes
  done
done
uptime >&2
