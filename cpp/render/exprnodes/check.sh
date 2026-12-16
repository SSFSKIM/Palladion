#!/usr/bin/env bash
# The n4-expr jobs (C12 N4 M3, D19): node-level identity of engine.expr_surface with today's Prepass on the same device.
# Run from the checkout root, inside tools/env.
#   cpp/render/exprnodes/check.sh <artifacts> [gpu|cover|identity|sweep|judge|calibrate]
# The corpus: the fixtures (cpp/render/exprnodes/tests/fixtures.h: today's expr tests' graphs, the two output orders of
# one graph in one package, the seam surfaces) and every frame of examples/expr_surface, built into a package (the
# daemon's build job: no GPU), at 1 and 8 shutter steps, under both evaluators (Tape, Kernel).
#   (a) `cover`, validated: over each corpus entry's covering subset (the frames whose shape signature is new:
#       evaluator, grid, steps, output order, chunking): identity (fused, and the separate form), the forced cut to the
#       finest chunk, the straddling cut (7-unit chunks), the fold (a fixture past kFold groups a chunk on every pass,
#       and its padding widened by a row), two output orders and reuse across frames, the negative controls A, F, I and
#       S, and the warm cost per structure.
#   (b) `identity`, only once (a)'s result at the same head has been read as passed: identity and the forced cut over
#       every frame, without validation (validation catches misuse of the API, which (a) covers on every shape).
#   No argument (`gpu`) runs (a), then (b) per executor only if its (a) passed.
#   `sweep` (timed; mac's metal alone, the mini alone): (a), then only if it passed, the timed sweep without validation
#       (check_gpu_test.cpp, SweepFitsAnUpperEnvelope, PLD_EXPRNODES_SWEEP=fit): the apple_tile rows' upper envelope.
#   `judge` (timed; the same): (a), then the table's rows against the same sweep's points (PLD_EXPRNODES_SWEEP=judge),
#       judged by N3's ruled form: medians of 7 after a discarded warm-up judge, single samples print; it fails when a
#       Calibrated row's median is over its estimate, or any median is over the bound in force; (a) is judged stamp-free
#       (graph::check::judge_runs, one bracket a pass template beside the empty one).
#   `calibrate` (timed; the same): (a), then N3's stamp-free calibration (check_gpu_test.cpp, CalibrateStampFree,
#       PLD_EXPRNODES_SWEEP=calibrate; calibrate_sweep.h): growing shapes of every pass bracketed once a template, two
#       passes over the sweep, every point, fit and row printed for the coordinator's read (it writes no row). Every
#       point goes to six artifacts (calibrate-artifacts/, N3's calibrate_io.h), which pld-exprnodes-refit reads back
#       (n4-expr-refit.log; its exit the rows' state, 6 "fitted, chain verdict owed" for a sitting whose over-charge
#       verdict passed); a Calibrated row comes only from that refit, offline, once a chain verdict is in. The run id is the gate's
#       ($PALLADION_GATE_RUN_ID, else runs/<id>/ in the output path), else "local".
#   The timed modes (sweep, judge, calibrate) run whole under the measure lock (tools/measure) and the GPU-quiet guard
#       (N3's cpp/graph/check/gpu_quiet.sh, sourced; below): refused by name before the measurement and after it while
#       the GPU is not quiet.
# Executors: mac metal, kosmickrisp; l4 vulkan; linux the lock's lavapipe.
set -euo pipefail
out=${1:?missing artifact directory}
mode=${2:-gpu}
# The first line: whether this run is a rehearsal (PLD_REHEARSAL=1 in the environment: printed, changing nothing that is
# measured; a rehearsal's artifacts are never offered or refit into a row), the mode and the head. The last: the
# wrapper's wall time. Printed once, by the outer process (a timed mode re-runs itself under the measure lock).
if [[ ${PLD_N4_EXPR_LOCKED-} != 1 ]]; then
  echo "n4-expr: rehearsal=$([[ ${PLD_REHEARSAL-} == 1 ]] && echo 1 || echo 0) mode=$mode head=$(git rev-parse HEAD 2> /dev/null || echo unknown) start=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  n4_wall_start=$SECONDS
  n4_wall() { echo "n4-expr: wall_s=$((SECONDS - n4_wall_start)) end=$(date -u +%Y-%m-%dT%H:%M:%SZ)"; }
else
  n4_wall() { :; }
fi
trap n4_wall EXIT
. cpp/graph/check/gpu_quiet.sh
case $mode in gpu|cover|identity|sweep|judge|calibrate) ;; *) echo "n4-expr: unknown mode $mode" >&2; exit 2 ;; esac
bin=build/release/bin
exe=pld-exprnodes-check
case "${PALLADION_GATE_HOST-}" in
  mac) executors=metal,kosmickrisp ;;
  l4) executors=vulkan ;;
  linux) executors=lavapipe ;;
  *) echo 'n4-expr: runs on the mac, l4 or linux host' >&2; exit 2 ;;
esac
if [[ $mode == sweep || $mode == judge || $mode == calibrate ]]; then
  [[ ${PALLADION_GATE_HOST-} == mac ]] || { echo "n4-expr: the $mode runs on the mac host (apple_tile's rows)" >&2; exit 2; }
  executors=metal
fi
# A timed mode runs whole under this machine's measure lock (tools/measure), so both reads of the GPU-quiet guard are
# taken under it. A lock not taken (tools/measure's 75) fails the run by name: the gate never reads it as a skip.
if [[ ( $mode == sweep || $mode == judge || $mode == calibrate ) && ${PLD_N4_EXPR_LOCKED-} != 1 ]]; then
  set +e
  env PLD_N4_EXPR_LOCKED=1 tools/measure bash "${BASH_SOURCE[0]}" "$@"
  s=$?
  set -e
  if [[ $s == 75 ]]; then
    echo "n4-expr: refused: the measure lock was not taken (tools/measure exited 75); nothing was measured"
    exit 1
  fi
  exit $s
fi
needed=("$bin/$exe" "$bin/palladiond" build/release/cpp/ir/pld-ir)
[[ $mode == calibrate ]] && needed+=("$bin/pld-exprnodes-refit" "$bin/graph-calibrate-refit")
for x in "${needed[@]}"; do
  [[ -x $x ]] || { echo "n4-expr: no $x (build first)" >&2; exit 2; }
done
if [[ $executors == lavapipe ]]; then
  [[ -f ${PALLADION_LAVAPIPE_ICD-} ]] || { echo 'n4-expr: missing lavapipe manifest' >&2; exit 1; }
fi
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-expr.XXXXXX")
# The daemon's runtime directory sits under /tmp, not under $scratch: macOS's TMPDIR is long enough to put the
# daemon's socket path past the platform's limit (103 bytes there, 107 on Linux). mktemp makes it mode 700.
rt=$(mktemp -d /tmp/pld-xr.XXXXXX)
trap 'rm -rf "$scratch" "$rt"; n4_wall' EXIT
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
  MTL_DEBUG_LAYER_ERROR_MODE PLD_EXPRNODES_FRAMES PLD_EXPRNODES_EVALUATORS PLD_EXPRNODES_SWEEP PLD_EXPRNODES_SWEEP_REPS \
  PLD_EXPRNODES_RUN_ID
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
export PLD_EXPRNODES_PACKAGES="$package" PLD_EXPRNODES_STEPS=1,8

suite=Check
covering="$suite.IdentityWithTodaysPrepass,$suite.AForcedCutGivesTheSameBytes,$suite.AStraddlingCutGivesTheSameBytes,$suite.AFoldedAxisGivesTheSameBytesAndItsPaddingWritesNothing,$suite.TwoOrdersAndReuseAcrossFrames,$suite.EachNegativeControlFailsItsOwnRegionOnly,$suite.WarmCostPerStructure"
identity="$suite.IdentityWithTodaysPrepass,$suite.AForcedCutGivesTheSameBytes"
sweep="$suite.SweepFitsAnUpperEnvelope"
calibrate="$suite.CalibrateStampFree"
listing=$("$bin/$exe" --gtest_list_tests 2>/dev/null) || { echo 'n4-expr: cannot list tests' >&2; exit 1; }
listed=$(awk -v s="$suite" '$0 == s "." { on=1; next } /^[^ ]/ { on=0 } on && /^  / { print s "." $1 }' <<<"$listing" \
  | paste -sd, -)
for required in ${covering//,/ } $sweep $calibrate; do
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

# The GPU-quiet guard of the timed modes (calibrate, sweep, judge): N3's, sourced (cpp/graph/check/gpu_quiet.sh, its
# gpu_quiet_read; no copy here): R1 a foreign palladiond and R2 a foreign Palladion binary, both reads; R3 the GPU over 5%
# utilized, the BEFORE read only; L1 the GPU's clients and mediaanalysisd's CPU share, logged. A BEFORE refusal (75
# here) skips the battery and fails the run by name, nothing measured; an AFTER refusal (1) fails the run by name,
# calibrate's artifacts marked REFUSED (pld-exprnodes-refit then exits 3). Both reads in n4-expr-gpu-quiet.log. The
# job's own palladiond (the package build's, its runtime directory $rt) is stopped by its pid first; one that lingers
# is the job's own to the guard by its --socket's directory, $rt, and by its pid.
own_daemon() {
  local p
  for p in $(lsof -t +D "$rt" 2> /dev/null | sort -u); do
    [[ $(ps -o comm= -p "$p" 2> /dev/null) == *palladiond ]] && echo "$p"
  done
  return 0
}
stop_own_daemon() {
  local p i
  for p in $(own_daemon); do kill "$p" 2> /dev/null || true; done
  for i in $(seq 1 30); do [[ -z $(own_daemon) ]] && return 0; sleep 0.5; done
  echo "n4-expr: the job's own palladiond did not stop; it is excluded from the guard" >&2
}
quiet() {  # quiet before|after [--artifacts <dir>]
  local phase=$1 artifacts= s=0 f
  [[ ${2-} == --artifacts ]] && artifacts=${3:?}
  set +e
  mkdir -p "$out/gpu-quiet"
  f="$out/gpu-quiet/guard.$phase.out"
  local PALLADION_RUNTIME_DIR=$rt
  export PALLADION_RUNTIME_DIR
  gpu_quiet_daemon_pid=$(own_daemon | head -1)
  gpu_quiet_read "$phase" > "$f" 2>&1 || s=$?
  if [[ $s != 0 ]]; then
    local line="refused: gpu-quiet $phase: $gpu_quiet_rule: $gpu_quiet_found"
    echo "$line" >> "$f"
    if [[ $phase == before ]]; then
      s=75
    else
      s=1
      # The measurement is void. Each artifact gets the typed record (calibrate_io.h's `refused when=after`, last,
      # overriding any verdict; after a newline, so a last line cut short never swallows it), as N3's
      # run_calibrate_filter.sh appends it; one that will not take it is removed. REFUSED beside them says the same to
      # pld-exprnodes-refit; a REFUSED that will not write (a full disk) must leave nothing a refit can fit: every file
      # of the directory is removed.
      if [[ -n $artifacts ]]; then
        local a
        for a in "$artifacts"/calibrate-expr-*.txt "$artifacts/$separate_dir"/calibrate-expr-*.txt; do
          [[ -f $a ]] || continue
          grep -q '^refused ' "$a" && continue
          if ! printf '\nrefused when=after rule=%s found=%s\n' "$gpu_quiet_rule" "$(gpu_quiet_pct "$gpu_quiet_found")" \
               2> /dev/null >> "$a"; then
            rm -f "$a" && echo "gpu-quiet $phase: $(basename "$a") did not take its refused record: removed" >> "$f"
          fi
        done
      fi
      if [[ -n $artifacts ]]; then
        local ad
        for ad in "$artifacts" "$artifacts/$separate_dir"; do  # the fused six's directory, and the separate six's
          [[ $ad == "$artifacts" || -d $ad ]] || continue
          if mkdir -p "$ad" 2> /dev/null && echo "$line" 2> /dev/null > "$ad/REFUSED"; then
            :
          elif rm -f "$ad"/calibrate-expr-*.txt 2> /dev/null && [[ -z $(ls "$ad"/calibrate-expr-*.txt 2> /dev/null) ]]; then
            echo "gpu-quiet $phase: REFUSED did not write in $ad: its artifacts were removed" >> "$f"
          else
            echo "gpu-quiet $phase: REFUSED did not write in $ad and its artifacts could not be removed: they are no measurement" >> "$f"
          fi
        done
      fi
    fi
  fi
  cat "$f" >> "$out/n4-expr-gpu-quiet.log"
  cat "$f"
  set -e
  return "$s"
}
# void_log <log>: after an AFTER refusal, the battery's log (the measurement) ends with the guard's refusal lines, after
# a newline (a last line cut short never swallows them); one that will not take them is quarantined, renamed
# <name>.refused.log (evidence, never read as a measurement), else removed.
void_log() {
  local log=$1
  [[ -e $log ]] || return 0
  if printf '\n%s\n' "$(grep '^refused: gpu-quiet after:' "$out/gpu-quiet/guard.after.out")" 2> /dev/null >> "$log"; then
    :
  elif mv -f "$log" "${log%.log}.refused.log" 2> /dev/null; then
    echo "n4-expr: $(basename "$log") could not be marked refused; quarantined as $(basename "${log%.log}").refused.log"
  elif rm -f "$log" 2> /dev/null && [[ ! -e $log ]]; then
    echo "n4-expr: $(basename "$log") could not be marked refused or quarantined; removed"
  else
    echo "n4-expr: $(basename "$log") could not be marked refused, quarantined or removed: it is no measurement"
  fi
}
# guard_clear <artifact> <battery exit>: N3's clearance of one sealed artifact (calibrate_io.h,
# clear_calibration_guard), once per artifact after a quiet after-read, inside the measure lock; every clearance call
# of the job is here. The battery passed (0): the full clearance, a refusal of it a named failure (non-zero). The
# battery failed: the refusal-only clearance, which exposes a recorded negative verdict (refused, 3) and never releases
# a passing one (that stays pending, 4); its refusal ("no negative verdict for this job") is expected, and the job
# fails on the battery's own exit.
guard_clear() {
  local a=$1 battery=$2
  if [[ $battery == 0 ]]; then
    "$bin/graph-calibrate-refit" --guard-clear "$a" >> "$out/n4-expr-guard-clear.log" 2>&1
  else
    "$bin/graph-calibrate-refit" --guard-clear --refusal-only "$a" >> "$out/n4-expr-guard-clear.log" 2>&1 || :
  fi
}
# timed <executor> <run> <cases> <artifacts or ""> [VAR=value...]: the guard around one timed battery.
timed() {
  local executor=$1 run=$2 cases=$3 artifacts=$4
  shift 4
  stop_own_daemon
  local g=0
  quiet before || g=$?
  if [[ $g != 0 ]]; then
    echo "n4-expr: $executor $run: refused: gpu-quiet before (exit $g; n4-expr-gpu-quiet.log): nothing was measured"
    guard_state=refused-before
    return 1
  fi
  local b=0
  battery "$(unvalidated_bin "$executor")" "$executor" "$run" "$cases" "$@" || b=1
  quiet after ${artifacts:+--artifacts "$artifacts"} || g=$?
  if [[ $g != 0 ]]; then
    void_log "$out/n4-expr-$executor-$run.log"
    echo "n4-expr: $executor $run: refused: gpu-quiet after (exit $g; n4-expr-gpu-quiet.log): the run is invalid${artifacts:+, its artifacts marked REFUSED}"
    guard_state=refused-after
    return 1
  fi
  guard_state=clear
  # The after-read passed: each sealed artifact takes N3's guard-clear record (guard_clear, below), the order being
  # before-read, the sitting (its seal and verdicts), after-read, guard-clear, refit. Without the record a sealed sweep
  # reads pending (4) however its verdict went; an after-read refusal (above) or an interrupted wrapper writes none.
  local a e
  if [[ -n $artifacts ]]; then
    [[ $b == 0 ]] ||
      echo "n4-expr: $executor $run: the battery failed: refusal-only clearance; a passing verdict stays pending"
    for a in "$artifacts"/calibrate-expr-*.txt; do
      [[ -f $a ]] || continue
      guard_clear "$a" "$b" || { e=$?; echo "n4-expr: $executor $run: $(basename "$a") did not take its guard-clear record (exit $e)"; b=1; }
    done
    # The separate six never decide the job (a fused-only sitting's status is the job's): a clearance they refuse is
    # logged, and their refit's readback (below) fails the job only where they do not read whole.
    for a in "$artifacts/$separate_dir"/calibrate-expr-*.txt; do
      [[ -f $a ]] || continue
      guard_clear "$a" "$b" || { e=$?; echo "n4-expr: $executor $run: separate $(basename "$a") did not take its guard-clear record (exit $e): logged, not the job's"; }
    done
  fi
  return $b
}

# The run id every artifact records (refit pools a sitting by it): the gate's ($PALLADION_GATE_RUN_ID where set, else
# from its artifact path, runs/<id>/...), else "local". Never the output directory's own name: under the gate that is
# "artifacts" for every run.
separate_dir=separate  # the separate form's six beside the fused six (calibrate_sweep.h, kSeparateArtifactDir)
guard_state=unread
run_id=local
if [[ -n ${PALLADION_GATE_RUN_ID-} ]]; then
  run_id=$PALLADION_GATE_RUN_ID
elif [[ $out =~ /runs/([^/]+)/ ]]; then
  run_id=${BASH_REMATCH[1]}
fi

rc=0
for executor in ${executors//,/ }; do
  if [[ $mode != identity ]] &&
     ! battery "$PWD/$bin/$exe" "$executor" cover "$covering" PLD_EXPRNODES_FRAMES=cover; then
    echo "n4-expr: $executor: the validated covering battery failed; its identity arms do not run"
    rc=1
    continue
  fi
  [[ $mode == cover ]] && continue
  if [[ $mode == calibrate ]]; then
    # The six artifacts (every point, written as measured) leave the run under $out; the CPU refit reads them back
    # here as a check that they are whole, and is the only source of a Calibrated row (offline, from the artifacts).
    artifacts="$out/calibrate-artifacts"
    mkdir -p "$artifacts"
    if timed "$executor" calibrate "$calibrate" "$artifacts" PLD_EXPRNODES_SWEEP=calibrate \
      PLD_EXPRNODES_RUN_ID="$run_id" PLD_EXPRNODES_ARTIFACT_DIR="$artifacts" PALLADION_GPU_NO_VALIDATION=1; then
      :
    else
      rc=1
      # Refused before: nothing was measured, so there is nothing to refit.
      [[ -n $(ls "$artifacts") ]] || continue
    fi
    # The refit's exit is the rows' state (artifact version 3): 6, fitted with the chain verdict owed (a later guarded
    # job's), is what a sitting that passed its over-charge verdict reads as; 0 once a chain verdict is in. Anything
    # else (refused 3, pending 4, a spec mismatch 1, unreadable 2, an incomplete sitting 7) fails the run by name.
    set +e
    "$bin/pld-exprnodes-refit" "$artifacts" > "$out/n4-expr-refit.log" 2>&1
    s=$?
    set -e
    if [[ $s == 6 ]]; then
      echo "n4-expr: the sitting's rows are fitted, chain verdict owed (n4-expr-refit.log)"
    elif [[ $s != 0 ]]; then
      echo "n4-expr: the sitting's artifacts do not refit to a fitted row (exit $s; $out/n4-expr-refit.log)"; rc=1
    fi
    # The separate form's six, a sitting of their own (their verdicts derived as the fused six's; each fit declares
    # kSeparateDispatches while a chunk records 2, so a refused verdict there is expected and fails nothing). Only
    # artifacts that do not read whole (2 unreadable, 7 incomplete) fail the run: the measurement is not all recorded.
    if [[ -d $artifacts/$separate_dir ]]; then
      set +e
      "$bin/pld-exprnodes-refit" "$artifacts/$separate_dir" > "$out/n4-expr-refit-separate.log" 2>&1
      s=$?
      set -e
      echo "n4-expr: the separate form's six refit with exit $s (n4-expr-refit-separate.log)"
      if [[ $s == 2 || $s == 7 ]]; then
        echo "n4-expr: the separate form's artifacts do not read whole (exit $s)"; rc=1
      fi
    fi
    # One line on the measurement's validity (the coordinator's ruling: a sitting is a measurement): the guard's two
    # reads (clear), and the sitting's own line (preflight passed, commits on plan, every point measured and written).
    sitting=$(grep -h '^calibrate-expr measurement ' "$out/n4-expr-$executor-calibrate.log" 2> /dev/null | tail -1 || :)
    valid=no
    [[ $guard_state == clear && $sitting == *" valid=yes "* ]] && valid=yes
    echo "n4-expr: measurement valid=$valid guard=$guard_state sitting: ${sitting:-none (the sitting printed no measurement line)}"
    continue
  fi
  if [[ $mode == sweep || $mode == judge ]]; then
    [[ $mode == sweep ]] && fit=fit || fit=judge
    timed "$executor" "$mode" "$sweep" "" PLD_EXPRNODES_SWEEP=$fit PALLADION_GPU_NO_VALIDATION=1 || rc=1
    continue
  fi
  battery "$(unvalidated_bin "$executor")" "$executor" identity "$identity" PLD_EXPRNODES_FRAMES=all \
    PALLADION_GPU_NO_VALIDATION=1 || rc=1
done
exit $rc
