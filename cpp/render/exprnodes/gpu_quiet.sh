#!/usr/bin/env bash
# The GPU-quiet guard of the n4-expr timed modes (check.sh's calibrate, sweep and judge; the coordinator's rule for
# every timed measuring script): a timed run is refused by name while another GPU application or another palladiond is
# alive, read before the measurement and after it. perf/tools/mark.sh sees GPU applications only through nvidia-smi
# (`gpu -` on the mini), so on macOS the GPU is read from IOKit's accelerator.
#   gpu_quiet.sh before <state dir> [own pid...]                      exit 0 quiet, 75 refused (nothing may be measured)
#   gpu_quiet.sh after  <state dir> [--artifacts <dir>] [own pid...]  exit 0 quiet, 75 refused: the measurement is
#       invalid, and <dir>/REFUSED holds why (pld-exprnodes-refit then refuses the sitting's artifacts by name)
# Refused, each by name, where (the coordinator's form):
#   1. a palladiond is alive other than the caller's own (its pids passed as own pids);
#   2. any other Palladion test or render binary is alive (palladion*, pld-*, pld_*, graph-*);
#   3. (before only) the accelerator's "Device Utilization %" is above 5; after, it is the run's own work winding down,
#      logged only;
# and logged, never refused (system clients come and go on a desktop Mac, and a false refusal costs a gap): the
# accelerator's user clients ("IOUserClientCreator" = "pid N, name"), and after, those started or ended since before.
# Each read is logged on stdout with mark.sh's line beside it. The commands are $GQ_IOREG, $GQ_PS and $GQ_MARK where set
# (the script test's stubs).
set -euo pipefail
[[ $# -ge 2 && ( $1 == before || $1 == after ) ]] || { echo "usage: gpu_quiet.sh before|after <state dir> [own pid...]" >&2; exit 2; }
phase=$1 state=$2
shift 2
artifacts=
if [[ ${1:-} == --artifacts ]]; then
  artifacts=${2:?--artifacts needs a directory}
  shift 2
fi
own=" $* "
ioreg_cmd=${GQ_IOREG:-ioreg}
ps_cmd=${GQ_PS:-ps}
mark_cmd=${GQ_MARK:-$(dirname "${BASH_SOURCE[0]}")/../../../perf/tools/mark.sh}
mkdir -p "$state"

refusals=()
command -v "$ioreg_cmd" > /dev/null || refusals+=("no $ioreg_cmd: the GPU cannot be read here")

# 1 and 2: the processes, by the basename of their command.
while read -r pid comm; do
  [[ -n ${pid:-} ]] || continue
  [[ $own == *" $pid "* ]] && continue
  name=${comm##*/}
  case "$name" in
    palladiond) refusals+=("a palladiond is alive (pid $pid)") ;;
    palladion*|pld-*|pld_*|graph-*) refusals+=("a Palladion binary is alive: $name (pid $pid)") ;;
  esac
done < <("$ps_cmd" -axo pid=,comm= 2> /dev/null || true)

# 3: the accelerator's utilization, every accelerator's.
if command -v "$ioreg_cmd" > /dev/null; then
  util=$("$ioreg_cmd" -r -c IOAccelerator -d 1 -w 0 2> /dev/null | grep -o '"Device Utilization %"=[0-9]*' |
    cut -d= -f2 | sort -n | tail -1 || true)
  if [[ -z $util ]]; then
    refusals+=("the accelerator reports no Device Utilization %")
  elif [[ $phase == before ]] && (( util > 5 )); then
    refusals+=("the GPU is ${util}% utilized")
  fi
  # 4: its user clients, the own pids aside.
  "$ioreg_cmd" -r -c IOAccelerator -l -w 0 2> /dev/null | grep -o '"IOUserClientCreator" = "pid [0-9]*, [^"]*"' |
    sed -E 's/.*"pid ([0-9]+), ([^"]*)"/\1 \2/' | while read -r pid name; do
      [[ $own == *" $pid "* ]] || echo "$pid $name"
    done | sort -u > "$state/clients.$phase"
  if [[ $phase == after && -f $state/clients.before ]]; then
    started=$(comm -13 "$state/clients.before" "$state/clients.after" | paste -sd, - || true)
    ended=$(comm -23 "$state/clients.before" "$state/clients.after" | paste -sd, - || true)
    echo "gpu_quiet after: GPU clients started during the run: ${started:-none}; ended: ${ended:-none} (logged, not refused)"
  fi
fi

mark=$("$mark_cmd" 2> /dev/null || echo "mark.sh: unreadable")
clients=$(wc -l < "$state/clients.$phase" 2> /dev/null | tr -d ' ' || echo 0)
echo "gpu_quiet $phase: utilization ${util:-?}% clients ${clients:-?} own [${own# }]; mark $mark"
if (( ${#refusals[@]} )); then
  for r in "${refusals[@]}"; do echo "gpu_quiet $phase: refused: $r"; done
  if [[ $phase == after && -n $artifacts ]]; then
    mkdir -p "$artifacts"
    { echo "the sitting is refused: the GPU was not quiet after the measurement"
      for r in "${refusals[@]}"; do echo "$r"; done; } > "$artifacts/REFUSED"
  fi
  exit 75
fi
echo "gpu_quiet $phase: quiet"
