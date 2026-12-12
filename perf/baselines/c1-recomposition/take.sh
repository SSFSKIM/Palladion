#!/usr/bin/env bash
# C1's recomposition rows that no gate job takes (docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md, FD16):
# the baseline C12's NA4 is read against. Run from the checkout root on the mini or the L4, inside tools/env, inside
# one timed hold a set, after an untimed `tools/gate run build` of the same checkout:
#   tools/gate hold <mac|l4> --timed --timeout <min> -- 'C1R_COMMIT=<sha> perf/baselines/c1-recomposition/take.sh <set>'
# (a hold syncs the worktree as it is and records no commit there, so the caller names the commit its clean worktree
# is at).
# Sets: w3d (FD16 S3 F2, F3/F4, F9), media (FD16 S3 F5a; the mini only), expr (FD16 S5), fixture (the fixture's cost
# per frame and G4's edit loop), sweep (the cache's levels by writers, K9.c's table).
# Every timed command takes the machine's measurement lock itself (tools/measure, or a script that execs it), so this
# script is not run under tools/measure. Output goes to $PALLADION_ARTIFACTS (the hold's artifact directory), raw, one
# file per tool run, and each file's sha256 is printed so the log proves the bytes.
set -euo pipefail
set="${1:?usage: take.sh w3d|media|expr|fixture|sweep}"
# C1R_TRIAL=1: the same commands at their smallest size, to prove the script on a host before a timed hold is spent
# on it (untimed; its figures are not rows and its output directory is named so).
trial="${C1R_TRIAL:-}"
if [ -n "$trial" ]; then frames=24 runs=1; else frames=240 runs=7; fi  # the fixture set's
out="${PALLADION_ARTIFACTS:?run through tools/gate hold}/$set${trial:+-trial}"
mkdir -p "$out"
sum() { if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -c1-64; else shasum -a 256 "$1" | cut -c1-64; fi; }
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
load() { if [ -r /proc/loadavg ]; then cut -d' ' -f1-3 /proc/loadavg; else sysctl -n vm.loadavg | tr -d '{}'; fi; }
# Foreign load beside a row, read before it starts and after it ends and never while it runs (a sampler would be load
# of its own): the load average; on Linux the CPU ticks the hypervisor gave to others (steal) of all ticks, both
# cumulative, so the row's share is the difference of the two lines; and on a machine with nvidia-smi the GPU's
# utilisation and memory with the compute processes on it (pid, short name and MiB). A tenant on the same physical GPU
# is not visible from inside the instance: that case is read from the row's own repetitions (the README's void rule).
cpu() { if [ -r /proc/stat ]; then awk '/^cpu /{s=0; for(i=2;i<=NF;i++) s+=$i; print "steal " $9 " of " s; exit}' /proc/stat; else echo "steal -"; fi; }
gpu() {
  command -v nvidia-smi > /dev/null || { echo "gpu -"; return; }
  echo "gpu $(nvidia-smi --query-gpu=utilization.gpu,memory.used --format=csv,noheader,nounits | tr -d ' ' | paste -sd'+' -)" \
    "apps $(nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits | tr -d ' ' | while IFS=, read -r pid mib; do
      echo "$pid:$(ps -o comm= -p "$pid" 2> /dev/null || echo '?'):$mib"; done | paste -sd'+' -)"
}
# The markers go to the script's own output (fd 3) whatever the step's command is redirected to.
exec 3>&1
step() { echo "=== $1 start $(now) load $(load) $(cpu) $(gpu)" >&3; shift; "$@"; echo "=== end $(now) load $(load) $(cpu) $(gpu)" >&3; }
echo "=== set $set${trial:+ (trial)} commit ${C1R_COMMIT:-$(cat .pld-sync-commit 2> /dev/null || git rev-parse HEAD)} $(uname -sm)"
case "$set" in
  w3d)
    # Run 1, by the w3d-replay job's own script (each of its rows takes the lock and notes uptime and the busiest
    # processes beside it), with this script's markers around the set.
    step w3d perf/tools/w3d/replay.sh "$out" ${trial:+4}
    ;;
  media)
    if [ -n "$trial" ]; then sizes=1080p reps=1; else sizes=1080p,4k reps=3; fi
    step media cpp/media/tools/run_bench.sh "$out/media.jsonl" release --sizes "$sizes" --reps "$reps"
    ;;
  expr)
    step expr cpp/render/expr/tools/run_bench.sh "$out/expr.jsonl" release ${trial:+--reps 1 --edits 1}
    ;;
  fixture|sweep)
    # A private daemon, cache and scratch, removed at the end: a timed run shares none with another session. The
    # packages are built first (the builder's typesetting starts the private daemon), then that daemon is stopped,
    # so no process of this set's own sits on the GPU beside a cost row; the cost tool renders in process.
    priv="$(mktemp -d "${TMPDIR:-/tmp}/c1r.XXXXXX")"
    trap 'rm -rf "$priv"' EXIT
    export PALLADION_RUNTIME_DIR="$priv/rt" PALLADION_CACHE_DIR="$priv/cache"
    mkdir -m 700 "$PALLADION_RUNTIME_DIR"  # the daemon refuses a runtime directory others can reach
    for scene in foundation_seams vertex_form; do
      python3 "examples/$scene/scene.py" --build --out "$priv/pkg-$scene" > /dev/null
    done
    build/release/bin/palladion daemon stop > /dev/null  # the private one: PALLADION_RUNTIME_DIR is still set
    unset PALLADION_RUNTIME_DIR PALLADION_CACHE_DIR
    cost() {  # <scene> <output name> [flags]: one run of the cost tool, its JSON to the output
      local scene="$1" name="$2"; shift 2
      step "cost $name" tools/measure build/release/bin/pld-cache-cost "$priv/pkg-$scene/scene.pldn" \
        --preset master-1080p --frames "$frames" ${@+"$@"} --scratch "$priv" > "$out/cost-$name.json"
    }
    if [ "$set" = sweep ]; then
      # The table the cache's defaults were chosen from (K9.c): zstd levels 3, 1, -1 and -5 by 1, 2, 4, 6 and 8
      # writers, validation off; on Linux also with it on, as that table was taken there.
      if [ -n "$trial" ]; then grid="--levels 3,-5 --writers 1,4"; else grid="--levels 3,1,-1,-5 --writers 1,2,4,6,8"; fi
      for scene in foundation_seams vertex_form; do
        # shellcheck disable=SC2086
        cost "$scene" "$scene" $grid
        # shellcheck disable=SC2086
        if [ "$(uname -s)" = Linux ]; then cost "$scene" "$scene-validation" $grid --validation; fi
      done
    else
    for scene in foundation_seams vertex_form; do
      cost "$scene" "$scene"
      # The same with the device's validation on, as the tool ran until this recomposition (its Vulkan rows in FD16
      # carry the layers' cost): for comparison with those rows only. On Metal the flag alone turns nothing on.
      if [ "$(uname -s)" = Linux ]; then cost "$scene" "$scene-validation" --validation; fi
    done
    edit() {  # <name> <scene> [edit]
      local name="$1" scene="$2"; shift 2
      step "edit $name" tools/measure python3 perf/tools/editloop/editloop.py --scene "$scene" --runs "$runs" \
        --flags "--size 1920x1080" ${1:+--edit "$1"} --out "$out/edit-$name"
    }
    edit foundation_seams-curve foundation_seams 'lambda x: x * x,=lambda x: x * x * 1.0{k},'
    edit vertex_form-curve vertex_form 'A * s * s + K=A * s * s * 1.0{k} + K'
    edit expr_surface-exprir expr_surface '3.0 * rounded=3.0{k} * rounded'
    edit foundation_seams foundation_seams
    edit vertex_form vertex_form
    edit expr_surface expr_surface
    fi
    ;;
  *) echo "take.sh: unknown set $set" >&2; exit 2 ;;
esac
# A hold's artifacts stay on the host, so the log carries them: each text file whole, after every row has ended,
# between markers, with the sha256 above proving the bytes. A file that is not text, or over 4 MiB, is listed only.
find "$out" -type f | sort | while read -r f; do echo "=== file ${f#"$out"/} sha256 $(sum "$f") bytes $(wc -c < "$f" | tr -d ' ')"; done
find "$out" -type f | sort | while read -r f; do
  if [ "$(wc -c < "$f")" -le 4194304 ] && grep -Iq . "$f"; then
    echo "=== begin ${f#"$out"/}"; cat "$f"; echo; echo "=== finish ${f#"$out"/}"
  fi
done
