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
#   (artifacts: n4-2d-sweep-fit.txt, the fit's lines; n4-2d-sweep-points.txt, the artifact every point is written to,
#   from which pld-overlay2d-refit refits on the CPU; no row is written). The judge runs production's rows over the
#   corpus: validated over the covering subset (Overlay2dJudge.Validated), then timed over every frame unvalidated
#   (Overlay2dJudge.Timed), each frame's resolve run judged by graph-check's judge_runs and the bound at run level.
set -euo pipefail
out=${1:?missing artifact directory}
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
finish() {
  pld_runtime_dir_finish "$bin/palladion"
  [[ -z $scratch ]] || rm -rf "$scratch"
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
if [[ $harness == sweep || $harness == judge ]]; then  # timed on the mini's Metal alone
  [[ ${PALLADION_GATE_HOST-} == mac ]] || { echo "n4-2d: $harness runs on the mac host (Metal) alone" >&2; exit 2; }
  executors=metal
fi
for exe in "$bin/pld-overlay2d-strips" "$bin/palladiond" build/release/cpp/ir/pld-ir; do
  [[ -x $exe ]] || { echo "n4-2d: no $exe (build first)" >&2; exit 2; }
done
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pld-n4-2d.XXXXXX")
mkdir -p "$out"
packages="" scenes="" skipped=""
if [[ $harness != sweep ]]; then
require=()
[[ $blobs == 1 ]] && require=(--require-all)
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
covering="$suite.NodeLevelIdentityWithTodaysResolve,$suite.AForcedCutToTheFinestChunkGivesEqualBytes,$suite.ACutStraddlingTheListBoundaryGivesEqualBytes,$suite.AFusedGridPastOneRowGivesEqualBytes,$suite.EveryWideTileWidthGivesEqualBytes,$suite.AnOverlayThatDrawsNothingWritesZeros,$suite.TwoPoisonPatternsGiveEqualProducts,$suite.EachNegativeControlFailsItsOwnComparisonOnly"
identity="$suite.NodeLevelIdentityWithTodaysResolve,$suite.AForcedCutToTheFinestChunkGivesEqualBytes,$suite.ACutStraddlingTheListBoundaryGivesEqualBytes"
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
# unless the executor ran once, its process completed once, and every case passed once.
battery() {
  local binary=$1 executor=$2 run=$3 cases=$4
  shift 4
  wait_for_battery || return 1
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
        if (ran[ex] != 1 || done != 1) { print "n4-2d: " ex " " run ": the run did not complete once"; bad=1 }
        for (j=1;j<=m;j++) if (ok[test[j]] != 1) { print "n4-2d: " ex " " run ": " test[j] " did not pass once"; bad=1 }
        exit bad
      }' | tee "$out/n4-2d-$executor-$run.log"
  local s=("${PIPESTATUS[@]}")
  set -e
  [[ ${s[0]} -eq 0 && ${s[1]} -eq 0 ]]
}

# The run id the sitting's fit names (a calibrated row's comment and kOverlay2dBracketNs name the same): the gate's,
# from its artifact path (runs/<id>/...), else "local".
run_id=local
[[ $out =~ /runs/([^/]+)/ ]] && run_id=${BASH_REMATCH[1]}
sweep_env=()
# The sitting's artifact (graph/check/calibrate_io.h), every point as the fit received it, under the gate's artifacts:
# cost.cpp's row is committed only from pld-overlay2d-refit over it.
artifact=$out/n4-2d-sweep-points.txt
[[ $harness == sweep ]] && sweep_env=(PLD_OVERLAY2D_RUN_ID="$run_id" PLD_OVERLAY2D_SWEEP_ARTIFACT="$artifact")
# gpu-quiet (the coordinator's rule for every timed measuring script, after a device sitting was measured while
# another session rendered on the mini's GPU through a daemon; N3's settled wording). Two reads, both under the measure
# lock (the timed jobs re-exec under tools/measure above): BEFORE, right before the timed binary starts, and AFTER,
# right after it exits, each logged in full, one item a line, prefixed "gpu-quiet before:" or "gpu-quiet after:".
#   R1 (both reads, before R2): a palladiond that is not this job's own (its own: one with a file open under this job's
#      PALLADION_RUNTIME_DIR; the sweep and the judge start none). A process table without this script's own pid
#      refuses ("the process table did not read"), as does, on macOS, an executable scan that failed (no lsof, or one
#      with no p/n records at all): nothing about R1 or R2 is known. A scan that worked but omits a process (one lsof
#      cannot read) leaves that process its ps name.
#   R2 (both reads): another Palladion test or render binary alive, judged by its executable, never its argv (macOS:
#      lsof's first txt entry, else ps's comm, a parenthesized name read as a basename; Linux: /proc/<pid>/exe): one under <root>/build/<preset>/(bin|cpp|rust)/ whose
#      CMakeCache.txt holds CMAKE_PROJECT_NAME:STATIC=Palladion, or whose basename begins pld_, pld-, graph- or
#      palladion. A palladiond is R1's alone; this job's own ancestors and descendants are excluded.
#   R3 (BEFORE only). macOS: the median of five samples, 0.5 s apart, each the largest "Device Utilization %" over every
#      IOAccelerator, above 5 (each sample logged; the first is often stale: an idle mini reads 71, then 0, 0, ...;
#      none read refuses: "the GPU's utilization did not read"). Linux: an app in nvidia-smi's list that is not this
#      job's (its own processes and daemon); with /dev/nvidia0 and no list read, refused ("the GPU's app list did not
#      read"); with no NVIDIA device, logged. AFTER logs one read and never refuses (our own work winding down). R1
#      and R2 are read at the end of the sampling.
#   L1 (logged only): IOAccelerator's "IOUserClientCreator" set; AFTER logs what was added and removed since BEFORE.
# gpu_quiet <before|after> prints the read and one "refused: gpu-quiet <when>: R<n>: <what>" line a finding (left in
# gpu_quiet_found), and returns 1 when it found any. perf/tools/mark.sh's line is logged with each read for the record.
# The whole guard is this function: C11's tools/measure --quiet-gpu replaces its body once it lands.
gpu_quiet_clients=""
gpu_quiet_pct() {  # <text> percent-escaped as calibrate_io.h escapes a string (its esc)
  printf '%s' "$1" | LC_ALL=C od -An -v -tu1 | LC_ALL=C awk '{
    for (i = 1; i <= NF; i++) { c = $i + 0
      if (c <= 32 || c >= 127 || c == 37 || c == 61 || c == 44 || c == 58 || c == 59) printf "%%%02X", c; else printf "%c", c } }'
}
gpu_quiet_utilization() {  # the largest "Device Utilization %" over every accelerator now, or nothing
  ioreg -r -c IOAccelerator -d 1 -w 0 2>/dev/null | grep -o '"Device Utilization %"=[0-9]*' | cut -d= -f2 | sort -n |
    tail -1 || true
}
gpu_quiet_exes() {  # macOS: lsof's txt records ("p<pid>", "n<path>" lines); 127 where there is no lsof
  command -v lsof > /dev/null || return 127
  lsof -d txt -Fpn 2>/dev/null
}
gpu_quiet_processes() {  # "pid ppid executable" a line; on macOS, $1 is gpu_quiet_exes's records
  if [[ $(uname -s) == Darwin ]]; then
    # The tree from ps; each executable from lsof's first txt entry for its pid (ps's comm is argv[0], which a launch
    # can make relative or change, and which falls back to "(name)" where the arguments do not read), else comm.
    local tree
    tree=$(ps -axo pid=,ppid= 2>/dev/null) || return 1
    awk 'FILENAME == ARGV[1] { if ($0 ~ /^p/) { p = substr($0, 2); seen = 0 } else if ($0 ~ /^n/ && !seen) { exe[p] = substr($0, 2); seen = 1 }; next }
         FILENAME == ARGV[2] { line = $0; sub(/^ *[0-9]+ /, "", line); comm[$1] = line; next }
         { print $1, $2, ($1 in exe) ? exe[$1] : comm[$1] }' \
      <(printf '%s\n' "$1") <(ps -axo pid=,comm= 2>/dev/null || true) <(echo "$tree")
  else
    local pid ppid comm
    ps -eo pid=,ppid=,comm= 2>/dev/null | while read -r pid ppid comm; do
      echo "$pid $ppid $(readlink "/proc/$pid/exe" 2>/dev/null || echo "$comm")"
    done
  fi
}
gpu_quiet() {
  local when=$1 os pid ppid exe base own ours="" x util="" clients apps r1=() r2=() r3=() listing samples="" i
  local exes="" lsof_rc=0 why
  os=$(uname -s)
  if [[ $os == Darwin ]]; then
    if [[ $when == before ]]; then
      for i in 1 2 3 4 5; do
        ((i == 1)) || sleep 0.5
        x=$(gpu_quiet_utilization)
        echo "gpu-quiet before: device utilization sample $i: ${x:-unread}%"
        [[ -z $x ]] || samples+="$x"$'\n'
      done
      util=$(printf '%s' "$samples" | sort -n | awk '{ v[NR] = $1 } END { if (NR) print v[int((NR + 1) / 2)] }')
      echo "gpu-quiet before: device utilization median ${util:-unread}%"
      if [[ -z $util ]]; then
        r3+=("the GPU's utilization did not read")
      elif ((util > 5)); then
        r3+=("the device utilization's median of five samples is ${util}%, above 5%")
      fi
    else
      util=$(gpu_quiet_utilization)
      echo "gpu-quiet after: device utilization ${util:-unread}%"
    fi
  fi
  if [[ $os == Darwin ]]; then
    exes=$(gpu_quiet_exes) || lsof_rc=$?
    if ! { grep -q '^p[0-9]' <<<"$exes" && grep -q '^n' <<<"$exes"; }; then
      # lsof exits 1 on a scan with omissions; only one that gave no records at all failed.
      why="exit $lsof_rc, no p/n records"
      [[ $lsof_rc != 127 ]] || why="not found"
      echo "gpu-quiet $when: the executable scan failed (lsof: $why)"
      r1+=("the process table did not read (lsof: $why)")
    fi
  fi
  listing=$(gpu_quiet_processes "$exes") || listing=""
  # This job's own: its ancestors, and its descendants (from its own pid only, never an ancestor's other children).
  own=" $(awk -v root=$$ '{ pp[$1] = $2 } END { own[root] = 1; do { grew = 0; for (p in pp) if (!(p in own) && (pp[p] in own)) { own[p] = 1; grew = 1 } } while (grew); for (p in own) printf "%s ", p }' <<<"$listing")"
  x=$(ps -o ppid= -p $$ 2>/dev/null | tr -d ' ')
  while [[ -n $x && $x != 0 && $x != 1 && $own != *" $x "* ]]; do own+="$x "; x=$(ps -o ppid= -p "$x" 2>/dev/null | tr -d ' '); done
  if ! awk -v me=$$ '$1 == me { found = 1 } END { exit !found }' <<<"$listing"; then
    r1+=("the process table did not read")
  fi
  while read -r pid ppid exe; do
    [[ -n $pid && $own != *" $pid "* ]] || continue
    base=${exe##*/}
    [[ ! $exe =~ ^\((.*)\)$ ]] || base=${BASH_REMATCH[1]}  # a name ps could only give in parentheses
    if [[ $base == palladiond ]]; then
      echo "gpu-quiet $when: palladiond pid $pid ($exe)"
      if [[ -n ${PALLADION_RUNTIME_DIR-} ]] &&
         lsof -a -p "$pid" -Fn 2>/dev/null | grep -qF "n$PALLADION_RUNTIME_DIR/"; then
        echo "gpu-quiet $when: palladiond pid $pid is this job's own ($PALLADION_RUNTIME_DIR)"
        ours+="$pid "
        continue
      fi
      r1+=("a palladiond that is not this job's is alive (pid $pid, $exe)")
    elif [[ $base == pld_* || $base == pld-* || $base == graph-* || $base == palladion* ]] ||
         { [[ $exe =~ ^(.*/build/[^/]+)/(bin|cpp|rust)/ ]] &&
           grep -qx 'CMAKE_PROJECT_NAME:STATIC=Palladion' "${BASH_REMATCH[1]}/CMakeCache.txt" 2>/dev/null; }; then
      echo "gpu-quiet $when: Palladion binary pid $pid ($exe)"
      r2+=("another Palladion test or render binary is alive (pid $pid, $exe)")
    fi
  done <<<"$listing"
  if [[ $os == Darwin ]]; then
    clients=$(ioreg -r -c IOAccelerator -l -w 0 2>/dev/null | grep -o '"IOUserClientCreator" = "pid [0-9]*, [^"]*"' |
      sed -E 's/^.* = "(.*)"$/\1/' | sort -u || true)
    while read -r x; do [[ -z $x ]] || echo "gpu-quiet $when: client $x"; done <<<"$clients"
    if [[ $when == after ]]; then
      while read -r x; do [[ -z $x ]] || echo "gpu-quiet after: client added $x"; done \
        < <(comm -13 <(echo "$gpu_quiet_clients") <(echo "$clients"))
      while read -r x; do [[ -z $x ]] || echo "gpu-quiet after: client removed $x"; done \
        < <(comm -23 <(echo "$gpu_quiet_clients") <(echo "$clients"))
    fi
    gpu_quiet_clients=$clients
  elif [[ -e /dev/nvidia0 ]]; then
    if apps=$(nvidia-smi --query-compute-apps=pid,process_name --format=csv,noheader 2>/dev/null); then
      while IFS=', ' read -r pid x; do
        [[ -n $pid ]] || continue
        if [[ $own == *" $pid "* || " $ours" == *" $pid "* ]]; then
          echo "gpu-quiet $when: GPU app pid $pid ($x), this job's own"
        else
          echo "gpu-quiet $when: GPU app pid $pid ($x)"
          [[ $when != before ]] || r3+=("a GPU app that is not this job's is running (pid $pid, $x)")
        fi
      done <<<"$apps"
    else
      echo "gpu-quiet $when: the GPU's app list did not read"
      [[ $when != before ]] || r3+=("the GPU's app list did not read")
    fi
  else
    echo "gpu-quiet $when: no NVIDIA device (/dev/nvidia0)"
  fi
  echo "gpu-quiet $when: mark $(perf/tools/mark.sh 2>/dev/null || echo unread)"
  gpu_quiet_found=() gpu_quiet_rule="" gpu_quiet_what=""  # all the findings; the first one's rule and what
  if ((${#r1[@]})); then gpu_quiet_rule=R1 gpu_quiet_what=${r1[0]}
  elif ((${#r2[@]})); then gpu_quiet_rule=R2 gpu_quiet_what=${r2[0]}
  elif ((${#r3[@]})); then gpu_quiet_rule=R3 gpu_quiet_what=${r3[0]}; fi
  for x in "${r1[@]+"${r1[@]}"}"; do gpu_quiet_found+=("refused: gpu-quiet $when: R1: $x"); done
  for x in "${r2[@]+"${r2[@]}"}"; do gpu_quiet_found+=("refused: gpu-quiet $when: R2: $x"); done
  for x in "${r3[@]+"${r3[@]}"}"; do gpu_quiet_found+=("refused: gpu-quiet $when: R3: $x"); done
  for x in "${gpu_quiet_found[@]+"${gpu_quiet_found[@]}"}"; do echo "$x"; done
  ((${#gpu_quiet_found[@]} == 0))
}

# refit_check <exit wanted>: pld-overlay2d-refit over the sitting's artifact on the CPU, its output kept as
# n4-2d-sweep-refit.txt (the coordinator's read); the job fails by name unless it exits as wanted (0: the fits ran;
# 4: a refused sitting, never fitted).
refit_check() {
  local want=$1 got=0
  "$bin/pld-overlay2d-refit" "$artifact" > "$out/n4-2d-sweep-refit.txt" 2>&1 || got=$?
  echo "n4-2d: refit ($out/n4-2d-sweep-refit.txt): exit $got; $(tail -1 "$out/n4-2d-sweep-refit.txt")"
  if [[ $got != "$want" ]]; then
    echo "n4-2d: the refit of $artifact exited $got, not $want"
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
    if [[ $harness == sweep && -f $artifact ]]; then
      if printf '\nrefused when=after rule=%s found=%s\n' "$gpu_quiet_rule" "$(gpu_quiet_pct "$gpu_quiet_what")" \
           2>/dev/null >> "$artifact"; then
        echo "n4-2d: $executor: the sitting's artifact is marked refused and is never fitted"
        refit_check 4
      elif rm -f "$artifact" 2>/dev/null && [[ ! -e $artifact ]]; then
        echo "n4-2d: $executor: the sitting's artifact was removed: it could not be marked refused"
      else
        echo "n4-2d: $executor: the sitting's artifact $artifact could not be marked refused or removed: it is no measurement"
      fi
    fi
    echo "n4-2d: $executor: the timed run is refused after it (gpu-quiet)"
    rc=1
    continue
  fi
  ((timed_rc == 0)) || { rc=1; continue; }
  if [[ $harness == sweep ]]; then
    # The fit's lines, apart: calibrate_cost's, printed by the binary (no row is written; the coordinator reads them),
    # and the artifact the refit reads, complete (its end line written).
    log="$out/n4-2d-$executor-$timed.log"
    if grep -q '"calibrate": "timed-summary"' "$log" && grep -q '"calibrate": "fit"' "$log"; then
      grep -E '^calibrate fit=|^calibrate row|^  (static const|inline constexpr)|"calibrate": "(fit|over_cap|timed-summary)"' \
        "$log" > "$out/n4-2d-sweep-fit.txt"
      echo "n4-2d: the sitting's fit ($run_id): $out/n4-2d-sweep-fit.txt"
    else
      echo "n4-2d: $executor: the sweep's timed log holds no fit and no summary" | tee "$out/n4-2d-sweep-fit.txt"
      rc=1
    fi
    if [[ -s $artifact ]] && grep -q '^end points=' "$artifact"; then
      echo "n4-2d: the sitting's artifact: $artifact ($(grep -c '^point ' "$artifact") points); refit: $bin/pld-overlay2d-refit $artifact"
      refit_check 0
    else
      echo "n4-2d: $executor: the sitting wrote no complete artifact at $artifact"
      rc=1
    fi
  fi
done
exit $rc
