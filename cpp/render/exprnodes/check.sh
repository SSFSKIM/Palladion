#!/usr/bin/env bash
# The n4-expr jobs (C12 N4 M3, D19): engine.expr_surface's streams, surface by surface, against their formulas evaluated on
# the CPU in binary64, and against themselves however the work is cut. Run from the checkout root, inside tools/env.
#   cpp/render/exprnodes/check.sh <artifacts> [gpu|cover|identity]
# The corpus: the fixtures (cpp/render/exprnodes/tests/fixtures.h: S5's expressions, every operation, the two output orders of
# one graph in one package, the seam surfaces, and one frame of many surfaces) and every frame of examples/expr_surface,
# built into a package (the daemon's build job: no GPU), at 1 and 8 shutter steps, under both evaluators (Tape, Kernel).
#   (a) `cover`, validated: over each corpus entry's covering subset (the frames whose shape signature is new): the streams
#       against their formulas, the forced cut to the finest chunk, the straddling cut (7-unit chunks), the fold (a fixture
#       past kFold groups a chunk on every pass, and its padding widened by a row), two output orders and reuse across
#       frames, the negative controls A, F, I and S, and the warm cost per structure.
#   (b) `identity`, only once (a)'s result at the same head has been read as passed: the formulas and the forced cut over
#       every frame, without validation (validation catches misuse of the API, which (a) covers on every shape).
#   No argument (`gpu`) runs (a), then (b) per executor only if its (a) passed.
# Executors: mac metal, kosmickrisp; l4 vulkan; linux the lock's lavapipe.
set -euo pipefail
out=${1:?missing artifact directory}
mode=${2:-gpu}
case $mode in gpu|cover|identity) ;; *) echo "n4-expr: unknown mode $mode" >&2; exit 2 ;; esac
bin=build/release/bin
exe=pld-exprnodes-check
case "${PALLADION_GATE_HOST-}" in
  mac) executors=metal,kosmickrisp ;;
  l4) executors=vulkan ;;
  linux) executors=lavapipe ;;
  *) echo 'n4-expr: runs on the mac, l4 or linux host' >&2; exit 2 ;;
esac
for x in "$bin/$exe" "$bin/palladiond" build/release/cpp/ir/pld-ir; do
  [[ -x $x ]] || { echo "n4-expr: no $x (build first)" >&2; exit 2; }
done
if [[ $executors == lavapipe ]]; then
  [[ -f ${PALLADION_LAVAPIPE_ICD-} ]] || { echo 'n4-expr: missing lavapipe manifest' >&2; exit 1; }
fi
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-expr.XXXXXX")
# The daemon's runtime directory sits under /tmp, not under $scratch: macOS's TMPDIR is long enough to put the
# daemon's socket path past the platform's limit (103 bytes there, 107 on Linux). mktemp makes it mode 700.
rt=$(mktemp -d /tmp/pld-xr.XXXXXX)
trap 'rm -rf "$scratch" "$rt"' EXIT
mkdir -p "$out"

# The package: expr_surface at its supported size, through this build's own daemon in a runtime directory of its own.
size=$(awk '$1 == "expr_surface" { for (i = 2; i <= NF; i++) if ($i == "--size") print $(i + 1) }' examples/SUPPORTED)
size=${size:-640x360}
PALLADION_RUNTIME_DIR="$rt" PALLADION_DAEMON_IDLE_EXIT=30 PALLADION_DAEMON="$PWD/$bin/palladiond" \
  PALLADION_PLD_IR="$PWD/build/release/cpp/ir/pld-ir" \
  python3 examples/expr_surface/scene.py --build --size "$size" --out "$scratch/expr_surface" \
  > "$out/n4-expr-build.log" 2>&1 || { echo 'n4-expr: expr_surface did not build' >&2; tail -20 "$out/n4-expr-build.log" >&2; exit 1; }
package=$scratch/expr_surface/scene.pldn
[[ -f $package ]] || { echo 'n4-expr: expr_surface built no package' >&2; exit 1; }

# Nothing inherited may pick other cases, repeat them, or turn validation off.
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS \
  PALLADION_GPU_COST PALLADION_GPU_PIPELINED_RATE PALLADION_GPU_FRAME_CHURN MTL_SHADER_VALIDATION MTL_DEBUG_LAYER \
  MTL_DEBUG_LAYER_ERROR_MODE PLD_EXPRNODES_FRAMES PLD_EXPRNODES_EVALUATORS
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
export PLD_EXPRNODES_PACKAGES="$package" PLD_EXPRNODES_STEPS=1,8

suite=Check
covering="$suite.EverySurfaceIsItsFormulas,$suite.AForcedCutGivesTheSameBytes,$suite.AStraddlingCutGivesTheSameBytes,$suite.AFoldedAxisGivesTheSameBytesAndItsPaddingWritesNothing,$suite.TwoOrdersAndReuseAcrossFrames,$suite.EachNegativeControlFailsItsOwnRegionOnly,$suite.AMissingFlagAndANonFiniteWordAreSeen,$suite.WarmCostPerStructure"
identity="$suite.EverySurfaceIsItsFormulas,$suite.AForcedCutGivesTheSameBytes"
listing=$("$bin/$exe" --gtest_list_tests 2>/dev/null) || { echo 'n4-expr: cannot list tests' >&2; exit 1; }
listed=$(awk -v s="$suite" '$0 == s "." { on=1; next } /^[^ ]/ { on=0 } on && /^  / { print s "." $1 }' <<<"$listing" \
  | paste -sd, -)
for required in ${covering//,/ }; do
  [[ ,$listed, == *",$required,"* ]] || { echo "n4-expr: missing $required in the test listing" >&2; exit 1; }
done

# On metal the unvalidated arm's binary is a launcher of the harness's own name that clears Metal's validation
# switches (which run_battery.sh sets and Metal reads at process start) and execs the harness.
unvalidated_bin() {
  local binary="$PWD/$bin/$exe"
  if [[ $1 != metal ]]; then echo "$binary"; return; fi
  mkdir -p "$scratch/unvalidated"
  printf '#!/usr/bin/env bash\nunset MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE\nexec %q "$@"\n' \
    "$binary" > "$scratch/unvalidated/$exe"
  chmod +x "$scratch/unvalidated/$exe"
  echo "$scratch/unvalidated/$exe"
}

# battery <binary> <executor> <run> <cases> [VAR=value...]: one run_battery.sh process over exactly <cases>; fails
# unless the executor ran once, its process completed once, and every case passed once.
battery() {
  local binary=$1 executor=$2 run=$3 cases=$4
  shift 4
  set +e
  env "$@" PALLADION_BATTERY_EXECUTORS="$executor" GTEST_FILTER="${cases//,/:}" \
    cpp/gpu/testkit/run_battery.sh "$binary" "$out/$executor-$run" 2>&1 \
    | awk -v ex="$executor" -v run="$run" -v cases="$cases" -v scratch="$scratch" -v home="$HOME" '
      BEGIN { m=split(cases,test,",") }
      /^== / { ran[$2]++ }
      /^\[ +OK +\]/ { ok[$4]++ }
      /^\[==========\].* ran\./ { done++ }
      { gsub(scratch, "<scratch>"); if (home != "") gsub(home, "~"); print }
      END {
        if (ran[ex] != 1 || done != 1) { print "n4-expr: " ex " " run ": the run did not complete once"; bad=1 }
        for (j=1;j<=m;j++) if (ok[test[j]] != 1) { print "n4-expr: " ex " " run ": " test[j] " did not pass once"; bad=1 }
        exit bad
      }' | tee "$out/n4-expr-$executor-$run.log"
  local s=("${PIPESTATUS[@]}")
  set -e
  [[ ${s[0]} -eq 0 && ${s[1]} -eq 0 ]]
}

rc=0
for executor in ${executors//,/ }; do
  if [[ $mode != identity ]] &&
     ! battery "$PWD/$bin/$exe" "$executor" cover "$covering" PLD_EXPRNODES_FRAMES=cover; then
    echo "n4-expr: $executor: the validated covering battery failed; its every-frame run does not start"
    rc=1
    continue
  fi
  [[ $mode == cover ]] && continue
  battery "$(unvalidated_bin "$executor")" "$executor" identity "$identity" PLD_EXPRNODES_FRAMES=all \
    PALLADION_GPU_NO_VALIDATION=1 || rc=1
done
exit $rc
