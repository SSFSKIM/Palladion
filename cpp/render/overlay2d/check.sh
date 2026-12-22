#!/usr/bin/env bash
# The n4-2d job (C12 N4's 2D nodes): run from the checkout root, inside tools/env.
#   cpp/render/overlay2d/check.sh <artifacts> [cpu|cover|identity|gpu] [scenes|wmath] [node|frames|sweep|judge]
#   (cover runs part 2's (a) alone; identity its (b) alone, which is launched only once (a)'s result at the same head
#   has been read as passed on every executor; no argument runs both, (b) gated on (a) per executor.)
# 1. The CPU part, on every host: every supported scene built into a package (the daemon's build job: no GPU) and the
#    adapter's strips compared with today's on every frame, under 1 and 8 shutter steps, at every wide-tile width (D4).
#    On mac and l4, which carry the narrated scenes' blobs, every scene must build (--require-all); on linux a scene
#    whose speech is not in the blob store is skipped by name, with its reason.
# 2. The GPU part (not with `cpu`): pld-overlay2d-check through the battery over the same packages at 1 and 8 steps,
#    on each executor of the host (mac: metal, kosmickrisp; l4: vulkan; linux: lavapipe), in two runs:
#    (a) validated, over each package's covering subset (PLD_OVERLAY2D_FRAMES=cover): D13a, the forced cut, D8's zeros,
#        the poison test and the negative controls (W-math's, for the node harness: 1080p with every case, then 4K
#        with node identity alone);
#    (b) only once (a) passed on that executor: the identity arms (D13a and the forced cut) over every frame, without
#        validation (validation catches misuse of the API, which (a) covers on every pass shape; identity needs every
#        frame).
#    Each run must list, run once and pass every case it names, and the harness checks the scenes it ran against
#    examples/SUPPORTED less the skips. On lavapipe, where today's cpp/rhi does not open, the harnesses are asked for
#    the determinism reference (PLD_OVERLAY2D_REFERENCE=determinism, set here and nowhere else) and say so on a line:
#    determinism and control-against-production only, not compared with today's renderer.
#   The corpus is examples/SUPPORTED's scenes (`scenes`, the default), or W-math (`wmath`: D20's descriptions of the
#   capture the gate puts at $PALLADION_GATE_BLOBS/W-math.pdl, 1080p and 4K, one step; its artifacts under wmath/): the
#   strips at each scale (part 1) and the batteries over it with the fixtures (part 2).
#   The harness is the node-level one (`node`, pld-overlay2d-check, the default) or, on the M2 integration branch beside
#   #402 only, the frame-level one (`frames`, pld-overlay2d-frames: D13b, D13c, N3's reuse; artifacts under frames/).
#   `sweep` and `judge` (pld-overlay2d-sweep; mac, Metal only): the n4-2d-sweep and n4-2d-judge jobs. The sweep is the
#   calibration sitting on N3's stamp-free form over synthetic frames (no packages, no CPU part; the corpus argument is
#   not read): its validated covering run (Overlay2dSweep.Validated), then, only if that passed, its timed run
#   unvalidated (Overlay2dSweep.Timed), whose points calibrate_cost fits in the binary, naming the gate's run id
#   (artifacts: n4-2d-sweep-fit.txt, the fits' lines; n4-2d-sweep-points-simple.txt and -complex.txt, the boundary
#   cut's artifacts a row, every point written to its row's, from which pld-overlay2d-refit refits on the CPU; no row
#   is written). The judge runs production's rows over the
#   corpus: validated over the covering subset (Overlay2dJudge.Validated), then timed over every frame unvalidated
#   (Overlay2dJudge.Timed), each frame's resolve run judged by graph-check's judge_runs and the bound at run level.
set -euo pipefail
out=${1:?missing artifact directory}
art_root=$out  # the node's artifact tree, the one the gate measures against its cap (artifact_guard)
mode=${2:-gpu}
scope=${3:-scenes}
harness=${4:-node}
case $harness in node|frames|sweep|judge) ;; *) echo "n4-2d: unknown harness $harness" >&2; exit 2 ;; esac
[[ $harness != sweep && $harness != judge || $mode != cpu ]] || { echo "n4-2d: $harness has no CPU part" >&2; exit 2; }
[[ $harness != sweep ]] || scope=scenes  # synthetic frames: no corpus, no blobs
case $mode in gpu|cpu|cover|identity) ;; *) echo "n4-2d: unknown mode $mode" >&2; exit 2 ;; esac
case $scope in scenes|wmath) ;; *) echo "n4-2d: unknown corpus $scope" >&2; exit 2 ;; esac
[[ $harness == frames || $harness == sweep || $harness == judge ]] && out=$out/$harness
if [[ $scope == wmath ]]; then
  out=$out/wmath
  pdl=${PALLADION_GATE_BLOBS-}/W-math.pdl
  [[ -n ${PALLADION_GATE_BLOBS-} && -f $pdl ]] || { echo 'n4-2d: no W-math capture in the gate blobs' >&2; exit 1; }
fi
# The timed jobs (sweep, judge) run whole under this machine's measurement lock (tools/measure: it serialises Palladion's
# own timed runs), so both gpu-quiet reads and the timed run between them are under it; a lock not taken in
# PALLADION_MEASURE_WAIT seconds (900 here) exits 75 by name, nothing measured.
if [[ ($harness == sweep || $harness == judge) && -z ${PLD_N4_2D_MEASURED-} ]]; then
  export PLD_N4_2D_MEASURED=1 PALLADION_MEASURE_WAIT=${PALLADION_MEASURE_WAIT:-900}
  exec tools/measure "$0" "$@"
fi
# The daemon runtime directory, chosen before anything starts (runtime_dir.sh: an inherited one kept, else its own under
# /tmp, mode 700; one too long for the daemon's socket refused by name). At exit the daemon started under its own is
# stopped and it is removed.
source "$(dirname "${BASH_SOURCE[0]}")/runtime_dir.sh"
pld_runtime_dir pld-n4-2d || exit 1
bin=build/release/bin
scratch=""
# artifact_guard: the gate copies a node's artifact tree back only while its bytes (every file's lstat size) are within
# ARTIFACT_CAP_MIB (tools/lib/gate.py, read from there; 64 MiB, said so, where it does not read); over it the node fails
# and the whole tree is deleted, the sealed point files with it. So at exit (every exit: one invocation of a job that
# runs this script twice, as n4-2d-resit does, measures the tree both have written) the tree is measured, and past the
# near mark, three quarters of the cap (48 MiB of 64: room left for what a job may still write after this script, and a
# job that comes near is told by name long before it can lose its sitting), files are dropped largest first until it is
# within it, the fit and the refit last and the sealed point files (n4-2d-sweep-points*: each row's artifact and its
# sidecars) never; each drop is a line here and in n4-2d-artifacts-dropped.txt. A tree still past the mark with only
# sealed files left fails the job by name. Returns 1 then.
artifact_guard() {
  [[ -d $art_root ]] || return 0
  local cap
  cap=$(sed -n -E 's/^ARTIFACT_CAP_MIB = ([0-9]+)([ #].*)?$/\1/p' tools/lib/gate.py 2>/dev/null | head -1)
  [[ -n $cap ]] || { cap=64; echo "n4-2d: the gate's artifact cap did not read from tools/lib/gate.py; taking $cap MiB"; }
  python3 -I - "$art_root" "$cap" <<'PY'
import os, sys
root, cap_mib = sys.argv[1], int(sys.argv[2])
cap = cap_mib << 20
near = cap * 3 // 4
note_name, sealed_prefix = "n4-2d-artifacts-dropped.txt", "n4-2d-sweep-points"
last = {"n4-2d-sweep-fit.txt", "n4-2d-sweep-refit.txt", note_name}
files = []
for d, _, names in os.walk(root):
    for n in names:
        p = os.path.join(d, n)
        try:
            files.append((os.path.relpath(p, root), n, os.lstat(p).st_size))
        except OSError:
            pass
total = sum(f[2] for f in files)
mib = lambda b: f"{b / 2**20:.1f} MiB"
mark = f"the near mark of {mib(near)}, three quarters of the gate's cap of {cap_mib} MiB"
if total <= near:
    print(f"n4-2d: artifacts {total} bytes ({mib(total)}), within {mark}")
    sys.exit(0)
print(f"n4-2d: artifacts {total} bytes ({mib(total)}), past {mark}: diagnostic files dropped, largest first")
sealed = sum(f[2] for f in files if f[1].startswith(sealed_prefix))
lines, kept = [], []
for rel, name, size in sorted((f for f in files if not f[1].startswith(sealed_prefix)),
                              key=lambda f: (f[1] in last, -f[2], f[0])):
    if total <= near:
        break
    try:
        os.remove(os.path.join(root, rel))
    except OSError as e:
        kept.append(f"{rel} ({e.strerror})")
        continue
    total -= size
    lines.append(f"dropped {rel} ({size} bytes)")
    print(f"n4-2d: {lines[-1]}")
if lines:
    with open(os.path.join(root, note_name), "a") as f:
        f.write("".join(l + "\n" for l in lines))
if total <= near:
    print(f"n4-2d: artifacts {total} bytes ({mib(total)}) after the drops, the sealed point files ({sealed} bytes) kept")
    sys.exit(0)
why = f"{', '.join(kept)} could not be dropped" if kept else "only the sealed point files are left"
print(f"n4-2d: the artifact tree stays at {total} bytes ({mib(total)}), past {mark}: {why} (sealed point files"
      f" {sealed} bytes); the job fails")
sys.exit(1)
PY
}
finish() {
  local st=$?
  pld_runtime_dir_finish "$bin/palladion"
  [[ -z $scratch ]] || rm -rf "$scratch"
  artifact_guard || { ((st != 0)) || st=1; }
  exit "$st"
}
trap finish EXIT
blobs=0
case "${PALLADION_GATE_HOST-}" in
  mac) executors=metal,kosmickrisp blobs=1 ;;
  l4) executors=vulkan blobs=1 ;;
  linux) executors=lavapipe ;;
  *) [[ $mode == cpu ]] || { echo 'n4-2d: the GPU part runs on the mac, l4 or linux host' >&2; exit 2; } ;;
esac
# PLD_N4_2D_EXECUTORS: a subset of the host's executors (the re-sit job's cover battery: metal alone), comma- or
# space-separated; any other, or a list that names none, refused.
if [[ -n ${PLD_N4_2D_EXECUTORS-} ]]; then
  asked=""
  for x in ${PLD_N4_2D_EXECUTORS//,/ }; do
    [[ ,$executors, == *",$x,"* ]] || { echo "n4-2d: PLD_N4_2D_EXECUTORS names $x, not one of this host's ($executors)" >&2; exit 2; }
    asked+="${asked:+,}$x"
  done
  [[ -n $asked ]] || { echo "n4-2d: PLD_N4_2D_EXECUTORS names no executor ('$PLD_N4_2D_EXECUTORS')" >&2; exit 2; }
  executors=$asked
fi
# PLD_N4_2D_NO_BLOBS=1: a host that carries no blob store (a hand run on another L4): every scene whose speech is not in
# the local store is skipped by name with its reason, as on linux, and the summary counts scenes run against skipped;
# W-math (a blob) is refused. Not for a gate host that carries the blobs: its run must require every scene.
if [[ ${PLD_N4_2D_NO_BLOBS-} == 1 ]]; then
  [[ $scope != wmath ]] || { echo 'n4-2d: W-math reads a blob; not with PLD_N4_2D_NO_BLOBS' >&2; exit 2; }
  blobs=0
  echo "n4-2d: no blob store (PLD_N4_2D_NO_BLOBS): a scene without its speech is skipped by name"
fi
# PLD_N4_2D_PACKAGES_ONLY=1: the scenes' packages are built and part 1's strips comparison is left out, said on a line:
# it is a CPU check, which the jobs without this carry. The scenes alone; `cpu`, which is that check, refuses it.
if [[ ${PLD_N4_2D_PACKAGES_ONLY-} == 1 ]]; then
  [[ $scope == scenes && $mode != cpu ]] || { echo 'n4-2d: PLD_N4_2D_PACKAGES_ONLY is for the GPU part over the scenes' >&2; exit 2; }
  echo "n4-2d: packages only (PLD_N4_2D_PACKAGES_ONLY): the CPU strips are not compared in this run"
fi
if [[ $harness == sweep || $harness == judge ]]; then  # timed on the mini's Metal alone
  [[ ${PALLADION_GATE_HOST-} == mac ]] || { echo "n4-2d: $harness runs on the mac host (Metal) alone" >&2; exit 2; }
  executors=metal
fi
for exe in "$bin/pld-overlay2d-strips" "$bin/palladiond" build/release/cpp/ir/pld-ir; do
  [[ ${PLD_N4_2D_PACKAGES_ONLY-} == 1 && $exe == *-strips ]] && continue
  [[ -x $exe ]] || { echo "n4-2d: no $exe (build first)" >&2; exit 2; }
done
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-2d.XXXXXX")
mkdir -p "$out"
packages="" scenes="" skipped=""
if [[ $harness != sweep ]]; then
require=()
[[ $blobs == 1 ]] && require=(--require-all)
[[ ${PLD_N4_2D_PACKAGES_ONLY-} == 1 ]] && require+=(--packages-only)
set +e
if [[ $scope == wmath ]]; then
  "$bin/pld-overlay2d-strips" --pdl "$pdl" --scales 1,2 --widths 8,16,32,64 | tee "$out/n4-2d-strips.jsonl"
else
  python3 cpp/render/overlay2d/tests/strips_corpus.py --out "$scratch" --steps 1,8 --widths 8,16,32,64 \
    ${require[@]+"${require[@]}"} | sed -e "s|$scratch|<scratch>|g" | tee "$out/n4-2d-strips.jsonl"
fi
strips=${PIPESTATUS[0]}
set -e
[[ $strips -eq 0 ]] || { echo "n4-2d: the strip comparison failed (exit $strips)" >&2; exit 1; }
[[ $mode == cpu ]] && exit 0

# The scenes: every one examples/SUPPORTED lists; each has its package, or (only where no blobs are) a skip the corpus
# driver printed, by name and reason.
[[ $scope == wmath ]] || while read -r line; do
  name=${line%%#*}; set -- $name
  [[ $# -gt 0 ]] || continue
  size=640x360
  for ((i = 2; i <= $#; i++)); do [[ ${!i} == --size ]] && { j=$((i + 1)); size=${!j}; }; done
  scenes+="${scenes:+,}$1"
  if [[ -f $scratch/$1/scene.pldn ]]; then
    packages+="${packages:+,}$scratch/$1/scene.pldn@$size"
    continue
  fi
  reason=$(sed -n -E "s/^\\{\"scene\": \"$1\", \"skipped\": \"([^\"]*)\"\\}\$/\\1/p" "$out/n4-2d-strips.jsonl")
  [[ $blobs == 0 && -n $reason ]] || { echo "n4-2d: $1 has no package" >&2; exit 1; }
  echo "n4-2d: $1 skipped: $reason"
  skipped+="${skipped:+;}$1:$reason"
done < examples/SUPPORTED
[[ $scope == wmath || -n $packages ]] || { echo 'n4-2d: no package to run' >&2; exit 1; }
[[ $scope == wmath ]] || echo "n4-2d: scenes run $(awk -F, '{print NF}' <<<"$packages"), skipped $(awk -F';' '{print NF}' <<<"$skipped")${skipped:+ ($skipped)}"
fi
if [[ $executors == lavapipe ]]; then
  [[ -f ${PALLADION_LAVAPIPE_ICD-} ]] || { echo 'n4-2d: missing lavapipe manifest' >&2; exit 1; }
fi
exe=pld-overlay2d-check
[[ $harness == frames ]] && exe=pld-overlay2d-frames
[[ $harness == sweep || $harness == judge ]] && exe=pld-overlay2d-sweep
[[ -x $bin/$exe ]] || { echo "n4-2d: no $bin/$exe (build first)" >&2; exit 2; }

# Nothing inherited may pick other cases, repeat them, or turn validation off: the battery's own modes and every GTest
# override go.
unset PALLADION_GPU_EXECUTOR PALLADION_GPU_NO_VALIDATION PALLADION_GPU_API_VALIDATION_ONLY PALLADION_GPU_HANG_TESTS \
  PALLADION_GPU_COST PALLADION_GPU_PIPELINED_RATE PALLADION_GPU_FRAME_CHURN MTL_SHADER_VALIDATION MTL_DEBUG_LAYER \
  MTL_DEBUG_LAYER_ERROR_MODE PLD_OVERLAY2D_FRAMES PLD_OVERLAY2D_REFERENCE PLD_OVERLAY2D_FAIL_REFERENCE \
  PLD_OVERLAY2D_SWEEP_PASSES PLD_OVERLAY2D_RUN_ID PLD_OVERLAY2D_SWEEP_ARTIFACT
for name in $(compgen -e); do
  case "$name" in
    VK_ADD_LAYER_PATH|VK_LAYER_PATH) ;;
    GTEST_*|VK_*) unset "$name" ;;
  esac
done
export PLD_OVERLAY2D_PACKAGES="$packages" PLD_OVERLAY2D_STEPS=1,8 PLD_OVERLAY2D_SCENES="$scenes" \
  PLD_OVERLAY2D_SKIPPED="$skipped"
unset PLD_OVERLAY2D_PDL PLD_OVERLAY2D_PDL_SCALES
[[ $scope == wmath ]] && export PLD_OVERLAY2D_PDL="$pdl" PLD_OVERLAY2D_PDL_SCALES=1,2

timed=identity timed_frames=all
if [[ $harness == sweep ]]; then
  suite=Overlay2dSweep identity="$suite.Timed" timed=timed
  covering="$suite.CrossingMergesFromItsThirdLayer,$suite.Validated"
elif [[ $harness == judge ]]; then
  suite=Overlay2dJudge covering="Overlay2dJudge.Validated" identity="Overlay2dJudge.Timed" timed=timed
elif [[ $harness == frames ]]; then
  suite=Overlay2dFrames
  covering="$suite.TheControlEqualsTodaysFrameAndTheProductionChainIsClassified,$suite.TheControlComparisonSeesOneCodeMovedInItsReadback,$suite.AHeldOverlayGivesTheSameFrameReadFromTheStorePublishedOrKept"
  identity="$suite.TheControlEqualsTodaysFrameAndTheProductionChainIsClassified"
else
suite=Overlay2dCheck
covering="$suite.NodeLevelIdentityWithTodaysResolve,$suite.AForcedCutToTheFinestChunkGivesEqualBytes,$suite.ACutStraddlingTheListBoundaryGivesEqualBytes,$suite.AFusedGridPastOneRowGivesEqualBytes,$suite.TheBoundaryCutGivesEqualBytes,$suite.EveryWideTileWidthGivesEqualBytes,$suite.AnOverlayThatDrawsNothingWritesZeros,$suite.TwoPoisonPatternsGiveEqualProducts,$suite.EachNegativeControlFailsItsOwnComparisonOnly"
identity="$suite.NodeLevelIdentityWithTodaysResolve,$suite.AForcedCutToTheFinestChunkGivesEqualBytes,$suite.ACutStraddlingTheListBoundaryGivesEqualBytes,$suite.TheBoundaryCutGivesEqualBytes"
fi
# W-math's validated covering run for the node harness goes in two: 1080p with every covering case, then 4K with node
# identity alone. Validation is for API misuse, which 1080p's cut arms show on every pass shape the 4K ones have; at 4K
# the forced cut (32,400 passes a frame) and the width sweep (up to 16,201) under the debug layer prove nothing more and
# cost most of the run. 4K's cut arms run in the unvalidated identity run, every frame.
covering_4k=""
if [[ $scope == wmath && $harness == node ]]; then
  covering_4k="$suite.NodeLevelIdentityWithTodaysResolve"
fi
listing=$("$bin/$exe" --gtest_list_tests 2>/dev/null) || { echo 'n4-2d: cannot list tests' >&2; exit 1; }
listed=$(awk -v s="$suite" '$0 == s "." { on=1; next } /^[^ ]/ { on=0 } on && /^  / { print s "." $1 }' <<<"$listing" \
  | paste -sd, -)
for required in ${covering//,/ }; do
  [[ ,$listed, == *",$required,"* ]] || { echo "n4-2d: missing $required in the test listing" >&2; exit 1; }
done

# The binary an unvalidated arm hands run_battery.sh. It starts every Metal child with the debug layer and shader
# validation switched on (MTL_DEBUG_LAYER, MTL_SHADER_VALIDATION), which Metal reads as the process starts; so on metal
# the arm's binary is a launcher of the harness's own name (the battery finds crash reports by it) that clears those
# switches and execs the harness, whose own validation PALLADION_GPU_NO_VALIDATION=1 turns off. Elsewhere the harness.
unvalidated_bin() {
  local binary="$PWD/$bin/$exe"
  if [[ $1 != metal ]]; then echo "$binary"; return; fi
  mkdir -p "$scratch/unvalidated"
  printf '#!/usr/bin/env bash\nunset MTL_DEBUG_LAYER MTL_SHADER_VALIDATION MTL_DEBUG_LAYER_ERROR_MODE\nexec %q "$@"\n' \
    "$binary" > "$scratch/unvalidated/$exe"
  chmod +x "$scratch/unvalidated/$exe"
  echo "$scratch/unvalidated/$exe"
}

# run_battery.sh refuses at once while an earlier battery process of this user is alive (one lock per user on the
# host, shared by every checkout's battery: another lane's run holds it as well as ours). Wait for it instead, up to
# PLD_N4_2D_LOCK_WAIT_S seconds (3600), saying so; past that the run fails without starting the battery.
wait_for_battery() {
  local lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid" bound=${PLD_N4_2D_LOCK_WAIT_S:-3600} waited=0 old
  while old=$(cat "$lock" 2>/dev/null) && [[ -n $old ]] && kill -0 "$old" 2>/dev/null; do
    if ((waited == 0)); then
      echo "n4-2d: waiting for an earlier battery process ($old, $(ps -o comm= -p "$old" 2>/dev/null || echo '?')), up to ${bound} s"
    fi
    if ((waited >= bound)); then
      echo "n4-2d: the earlier battery process ($old) still holds the GPU after ${waited} s; not starting"
      return 1
    fi
    sleep 5
    waited=$((waited + 5))
  done
  ((waited == 0)) || echo "n4-2d: the battery lock cleared after ${waited} s"
}

# battery <binary> <executor> <run> <cases> [VAR=value...]: one run_battery.sh process over exactly <cases>; fails
# unless the executor ran once, its process completed once, and every case passed once. Every line goes to stdout (the
# job's log); the artifact copy, n4-2d-<executor>-<run>.log, leaves out the covering run's per-frame shape-signature
# lines (`{"signature": ...}`, tens of kilobytes each: 2,448 of them were 75 MB of one re-sit's 76) and ends with
# their count.
battery() {
  local binary=$1 executor=$2 run=$3 cases=$4
  shift 4
  wait_for_battery || return 1
  set +e
  env "$@" PALLADION_BATTERY_EXECUTORS="$executor" GTEST_FILTER="${cases//,/:}" \
    cpp/gpu/testkit/run_battery.sh "$binary" "$out/$executor-$run" 2>&1 \
    | awk -v ex="$executor" -v run="$run" -v cases="$cases" -v scratch="$scratch" -v home="$HOME" \
        -v art="$out/n4-2d-$executor-$run.log" '
      function emit(l) { print l; if (l ~ /^\{"signature": /) sig++; else print l > art }
      BEGIN { m=split(cases,test,","); printf "" > art }
      /^== / { ran[$2]++ }
      /^\[ +OK +\]/ { ok[$4]++ }
      /^\[==========\].* ran\./ { done++ }
      { gsub(scratch, "<scratch>"); if (home != "") gsub(home, "~"); emit($0) }
      END {
        if (ran[ex] != 1 || done != 1) { emit("n4-2d: " ex " " run ": the run did not complete once"); bad=1 }
        for (j=1;j<=m;j++) if (ok[test[j]] != 1) { emit("n4-2d: " ex " " run ": " test[j] " did not pass once"); bad=1 }
        if (sig) print "n4-2d: " ex " " run ": " sig " shape-signature lines left out of this copy (the job log has them)" > art
        exit bad
      }'
  local s=("${PIPESTATUS[@]}")
  set -e
  [[ ${s[0]} -eq 0 && ${s[1]} -eq 0 ]]
}

# The run id the sitting's fit names (a calibrated row's comment and kOverlay2dBracketNs name the same): the gate's,
# from its artifact path (runs/<id>/...), else "local".
run_id=local
[[ $out =~ /runs/([^/]+)/ ]] && run_id=${BASH_REMATCH[1]}
sweep_env=()
# The sitting's artifacts (graph/check/calibrate_io.h), one a row of the boundary cut, every point as its row's fit
# received it, under the gate's artifacts: the binary is given the base path and writes -simple and -complex beside its
# extension; cost.cpp's rows are committed only from pld-overlay2d-refit over both.
artifact_base=$out/n4-2d-sweep-points.txt
artifacts=("$out/n4-2d-sweep-points-simple.txt" "$out/n4-2d-sweep-points-complex.txt")
[[ $harness == sweep ]] && sweep_env=(PLD_OVERLAY2D_RUN_ID="$run_id" PLD_OVERLAY2D_SWEEP_ARTIFACT="$artifact_base")
# gpu-quiet (the coordinator's rule for every timed measuring script): N3's guard, cpp/graph/check/gpu_quiet.sh, whose
# header states its rules (R1 a foreign palladiond, R2 another Palladion binary, R3 a busy GPU before the run; L1 and
# mediaanalysisd's CPU logged), read twice under the measure lock (the timed jobs re-exec under tools/measure above):
# BEFORE, right before the timed binary starts, and AFTER, right after it exits, every item logged as a
# "gpu-quiet <when>:" line. The sweep and the judge start no palladiond of their own.
# gpu_quiet <before|after> runs the read; when it refuses, it prints one "refused: gpu-quiet <when>: R<n>: <what>" line
# (gpu_quiet_rule, gpu_quiet_what) and returns 1.
# shellcheck source=../../graph/check/gpu_quiet.sh
source cpp/graph/check/gpu_quiet.sh
gpu_quiet() {
  local when=$1
  gpu_quiet_what=""
  gpu_quiet_read "$when" && return 0
  gpu_quiet_what=$gpu_quiet_found
  echo "refused: gpu-quiet $when: $gpu_quiet_rule: $gpu_quiet_what"
  return 1
}

# guard_clear <artifact> <the timed battery's exit>: N3's guard clearance (calibrate_io.h's clear_calibration_guard),
# every call to graph-calibrate-refit's --guard-clear family in this one place. Called only after a quiet after-read,
# still under the measure lock; a sealed sweep without it reads pending (4) whatever its verdict, so a refused after-read
# or an interrupted run never leaves a passing artifact. Returns 1 on a clearance that failed (named).
guard_clear() {
  local art=$1 battery=$2 gc
  if [[ ! -s $art ]] || ! grep -q '^end points=' "$art"; then return 0; fi  # nothing sealed; the job names it below
  if ((battery != 0)); then
    # A failed battery: N3's refusal-only clearance (never a plain one) exposes a refused verdict this job recorded, and
    # never releases a passing one, which stays uncleared (pending); the job fails either way.
    local standing=0 status
    if "$bin/graph-calibrate-refit" --guard-clear --refusal-only "$art" > /dev/null 2>&1; then
      echo "n4-2d: the timed battery exited $battery; its refused verdict is exposed (refused-only clearance)"
    else
      echo "n4-2d: the sitting's artifact stays uncleared (pending): the timed battery exited $battery"
    fi
    status=$("$bin/graph-calibrate-refit" --status "$art" 2>&1) || standing=$?
    echo "n4-2d: the sitting's artifact standing (graph-calibrate-refit --status): exit $standing; $status"
    return 0
  fi
  if gc=$("$bin/graph-calibrate-refit" --guard-clear "$art" 2>&1); then
    echo "n4-2d: the sitting's artifact is guard-cleared (the timed battery exited 0 and the after-read passed)"
  else
    echo "n4-2d: the guard clearance of $art failed: $gc"
    return 1
  fi
}

# refit_check <exit wanted>: pld-overlay2d-refit over the sitting's artifacts (both rows, one sitting) on the CPU, its
# output kept as n4-2d-sweep-refit.txt (the coordinator's read); the job fails by name unless it exits as wanted (its
# exit is the sitting's standing: 6 a measured sitting's chain owed, the fits run as a record; 3 refused, never fitted).
refit_check() {
  local want=$1 got=0 present=() a
  for a in "${artifacts[@]}"; do [[ -f $a ]] && present+=("$a"); done
  ((${#present[@]})) || { echo "n4-2d: no artifact of the sitting is left to refit"; rc=1; return; }
  "$bin/pld-overlay2d-refit" "${present[@]}" > "$out/n4-2d-sweep-refit.txt" 2>&1 || got=$?
  echo "n4-2d: refit ($out/n4-2d-sweep-refit.txt): exit $got; $(tail -1 "$out/n4-2d-sweep-refit.txt")"
  if [[ $got != "$want" ]]; then
    echo "n4-2d: the refit of ${present[*]} exited $got, not $want"
    rc=1
  fi
}

rc=0
for executor in ${executors//,/ }; do
  # Today's cpp/rhi does not open on lavapipe (llvmpipe lacks 4x samples), so there, and only there, both harnesses
  # are asked for the determinism reference; each says which reference it used on a line. Nothing inherited can ask
  # it (cleared above): an oracle that fails to open anywhere else fails the run.
  reference=()
  [[ $executor == lavapipe ]] && reference=(PLD_OVERLAY2D_REFERENCE=determinism)
  scales=()
  [[ -n $covering_4k ]] && scales=(PLD_OVERLAY2D_PDL_SCALES=1)
  if [[ $mode != identity ]] &&
     ! { battery "$PWD/$bin/$exe" "$executor" cover "$covering" PLD_OVERLAY2D_FRAMES=cover \
           ${scales[@]+"${scales[@]}"} ${reference[@]+"${reference[@]}"} &&
         { [[ -z $covering_4k ]] ||
           battery "$PWD/$bin/$exe" "$executor" cover-4k "$covering_4k" PLD_OVERLAY2D_FRAMES=cover \
             PLD_OVERLAY2D_PDL_SCALES=2 ${reference[@]+"${reference[@]}"}; }; }; then
    echo "n4-2d: $executor: the validated covering battery failed; its identity arms do not run"
    rc=1
    continue
  fi
  [[ $mode == cover ]] && continue
  # A BEFORE refusal exits 75: nothing is measured, and the gate reads any exit but 0 as the job's failure (never a
  # skip).
  if [[ $timed == timed ]] && ! gpu_quiet before; then
    echo "n4-2d: $executor: the timed run is refused before it starts (gpu-quiet); nothing was measured"
    exit 75
  fi
  timed_rc=0
  battery "$(unvalidated_bin "$executor")" "$executor" "$timed" "$identity" PLD_OVERLAY2D_FRAMES=$timed_frames \
    PALLADION_GPU_NO_VALIDATION=1 ${reference[@]+"${reference[@]}"} ${sweep_env[@]+"${sweep_env[@]}"} || timed_rc=1
  # The AFTER read runs whatever the battery's exit: a timed run that failed late (the fused/separate pair, after the
  # artifact is sealed) may have measured, and another program overlapping it must still void the artifact.
  # An AFTER refusal (R1 or R2) fails the job; the sweep's artifact is marked refused by calibrate_io.h's line after its
  # end (`refused when=after rule=R<n> found=<what>`, the first finding), which every reader and pld-overlay2d-refit
  # refuse by name: never fitted. The line follows a newline (a last line cut short never swallows it; readers skip
  # the blank line). An artifact the line does not append to (a full disk) is removed: none is left that can be fitted.
  if [[ $timed == timed ]] && ! gpu_quiet after; then
    if [[ $harness == sweep ]]; then
      marked=0
      for artifact in "${artifacts[@]}"; do
        [[ -f $artifact ]] || continue
        if printf '\nrefused when=after rule=%s found=%s\n' "$gpu_quiet_rule" "$(gpu_quiet_pct "$gpu_quiet_what")" \
             2>/dev/null >> "$artifact"; then
          echo "n4-2d: $executor: the sitting's artifact $artifact is marked refused and is never fitted"
          marked=1
        elif rm -f "$artifact" 2>/dev/null && [[ ! -e $artifact ]]; then
          echo "n4-2d: $executor: the sitting's artifact $artifact was removed: it could not be marked refused"
        else
          echo "n4-2d: $executor: the sitting's artifact $artifact could not be marked refused or removed: it is no measurement"
        fi
      done
      ((marked == 0)) || refit_check 3
    fi
    echo "n4-2d: $executor: the timed run is refused after it (gpu-quiet)"
    rc=1
    continue
  fi
  if [[ $harness == sweep ]]; then
    for artifact in "${artifacts[@]}"; do guard_clear "$artifact" "$timed_rc" || rc=1; done
  fi
  ((timed_rc == 0)) || { rc=1; continue; }
  if [[ $harness == sweep ]]; then
    # The fit's lines, apart: calibrate_cost's, printed by the binary (no row is written; the coordinator reads them),
    # and the artifact the refit reads, complete (its end line written).
    log="$out/n4-2d-$executor-$timed.log"
    if grep -q '"calibrate": "timed-summary"' "$log" && grep -q '"calibrate": "fit"' "$log"; then
      grep -E '^calibrate fit=|^calibrate row|^  (static const|inline constexpr)|"calibrate": "(fit|over_cap|timed-summary|rounding|commands|plan_charge|sweep_verdict)"' \
        "$log" > "$out/n4-2d-sweep-fit.txt"
      echo "n4-2d: the sitting's fit ($run_id): $out/n4-2d-sweep-fit.txt"
    else
      echo "n4-2d: $executor: the sweep's timed log holds no fit and no summary" | tee "$out/n4-2d-sweep-fit.txt"
      rc=1
    fi
    complete=1
    for artifact in "${artifacts[@]}"; do
      if [[ -s $artifact ]] && grep -q '^end points=' "$artifact"; then
        echo "n4-2d: the sitting's artifact: $artifact ($(grep -c '^point ' "$artifact") points)"
      else
        echo "n4-2d: $executor: the sitting wrote no complete artifact at $artifact"
        complete=0
        rc=1
      fi
    done
    if ((complete)); then
      echo "n4-2d: refit: $bin/pld-overlay2d-refit ${artifacts[*]}"
      refit_check 6
      # A measured sitting passes only where each artifact reads chain owed (6) through N3's reader, apart from the
      # refit's own exit: a refused sweep verdict (3), an uncleared or failed clearance (4) fail the run by name.
      for artifact in "${artifacts[@]}"; do
        standing=0
        status=$("$bin/graph-calibrate-refit" --status "$artifact" 2>&1) || standing=$?
        echo "n4-2d: the sitting's artifact standing (graph-calibrate-refit --status $artifact): exit $standing; $status"
        if [[ $standing != 6 ]]; then
          echo "n4-2d: $executor: $artifact reads exit $standing, not chain owed (6): the sitting did not pass"
          rc=1
        fi
      done
    fi
  fi
done
exit $rc
