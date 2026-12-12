#!/usr/bin/env bash
# C1's recomposition rows that no gate job takes (docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md, FD16):
# the baseline C12's NA4 is read against. Run from the checkout root on the mini or the L4, inside tools/env, inside
# one timed hold a set, after an untimed `tools/gate run build` of the same checkout:
#   tools/gate hold <mac|l4> --timed --timeout <min> -- 'C1R_COMMIT=<sha> perf/baselines/c1-recomposition/take.sh <set>'
# (a hold syncs the worktree as it is and records no commit there, so the caller names the commit its clean worktree
# is at).
# Sets: w3d (FD16 S3 F2, F3/F4, F9), media (FD16 S3 F5a; the mini only), expr (FD16 S5), fixture (the fixture's cost
# per frame), edit (G4's edit loop), sweep (the cache's levels by writers, K9.c's table).
# Every timed command takes the machine's measurement lock itself (tools/measure, or a script that execs it), so this
# script is not run under tools/measure. Output goes to $PALLADION_ARTIFACTS (the hold's artifact directory), raw, one
# file per tool run, and each file's sha256 is printed so the log proves the bytes.
set -euo pipefail
set="${1:?usage: take.sh w3d|media|expr|fixture|edit|sweep}"
# A hold syncs the worktree as it is and records no commit on the host, so the caller names the commit.
commit="${C1R_COMMIT:?name the commit the clean worktree is at}"
# C1R_TRIAL=1: the same commands at their smallest size, to prove the script on a host before a timed hold is spent
# on it (untimed; its figures are not rows and its output directory is named so).
trial="${C1R_TRIAL:-}"
if [ -n "$trial" ]; then frames=24 runs=1; else frames=240 runs=7; fi  # the fixture, edit and sweep sets'
out="${PALLADION_ARTIFACTS:?run through tools/gate hold}/$set${trial:+-trial}"
mkdir -p "$out"
sum() { if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -c1-64; else shasum -a 256 "$1" | cut -c1-64; fi; }
# What else the machine was doing beside a row: one line of perf/tools/mark.sh before it starts and one after it ends
# (the time, the seconds since boot, the load, on Linux the stolen ticks and the GPU's processes). The markers go to
# the script's own output (fd 3) whatever the step's command is redirected to. A step's tool takes the measurement
# lock itself, after the start marker: a row whose span is much longer than its tool's own time waited for the lock.
exec 3>&1
step() { echo "=== $1 start $(perf/tools/mark.sh)" >&3; shift; "$@"; echo "=== end $(perf/tools/mark.sh)" >&3; }
# Whatever ends the script (a row that fails, the hold's time-out), the rows already taken go into the log: a hold's
# artifacts stay on the host, so the log is the record. Each file is listed with its sha256, then each text file is
# written whole between markers (one that is not text, or over 4 MiB, is listed only). Then the set's private
# directory, if it made one, is removed.
priv=
finish() {
  rc=$?
  set +e
  find "$out" -type f | sort | while read -r f; do echo "=== file ${f#"$out"/} sha256 $(sum "$f") bytes $(wc -c < "$f" | tr -d ' ')"; done
  find "$out" -type f | sort | while read -r f; do
    if [ "$(wc -c < "$f")" -le 4194304 ] && grep -Iq . "$f"; then
      echo "=== begin ${f#"$out"/}"; cat "$f"; echo; echo "=== finish ${f#"$out"/}"
    fi
  done
  case "$priv" in /tmp/c1r.*) rm -rf "$priv" ;; esac
  echo "=== set $set exit $rc"
  exit "$rc"
}
trap finish EXIT
echo "=== set $set${trial:+ (trial)} commit $commit $(uname -sm)"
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
    priv="$(mktemp -d /tmp/c1r.XXXXXX)"  # short: the daemon's socket path is limited to 103 bytes, and macOS's TMPDIR is long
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
    fi
    ;;
  edit)
    # G4's edit loop, as an agent meets it: with the SDK's bytecode on disk. A gate job's Python runs with
    # PYTHONDONTWRITEBYTECODE set (tools/lib/py sets it for the gate's own scripts and a job inherits it), and a host
    # checkout holds no __pycache__ until something outside a job writes one (the sync leaves ignored files out), so
    # without this step every process of a row would compile the SDK from source, or not, by what ran there before.
    # Both trees tools/env puts on PYTHONPATH: a scene with a lock directory (foundation_seams) imports the materializer.
    sdk="python/palladion python/palladion_materializer/src"
    # shellcheck disable=SC2086
    env -u PYTHONDONTWRITEBYTECODE python3 -m compileall -q $sdk > /dev/null
    # shellcheck disable=SC2086
    echo "=== bytecode $(find $sdk -name '*.pyc' | wc -l | tr -d ' ') files for $(find $sdk -name '*.py' | wc -l | tr -d ' ') sources"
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
    ;;
  *) echo "take.sh: unknown set $set" >&2; exit 2 ;;
esac
