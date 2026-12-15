#!/usr/bin/env bash
# The GPU-quiet guard of the n4-expr timed modes (check.sh's calibrate, sweep and judge), N3's settled rule text: two
# reads, both under the measure lock, BEFORE right before the measuring binary starts and AFTER right after it exits.
#   gpu_quiet.sh before|after <state dir> [--own-daemon <pid>]... [--artifacts <dir>]
# R1 foreign daemon (both reads): a palladiond that is not the job's own (--own-daemon: the one the job started, or
#    whose runtime directory is the job's PALLADION_RUNTIME_DIR; the caller finds it). Checked before R2.
# R2 foreign Palladion binary (both reads): any other Palladion test or render binary alive: a process whose executable
#    (never its argv; ps -axo pid=,ppid=,comm=) lies under a Palladion build tree's bin/, cpp/ or rust/ output, or whose
#    basename begins pld_, pld-, graph- or palladion; this job's own ancestors and descendants excluded.
# R3 GPU busy (BEFORE only): the median of five samples, 0.5 s apart, of the largest "Device Utilization %" of
#    `ioreg -r -c IOAccelerator -d 1 -w 0`, above 5 (every sample logged). The first sample can be stale (C11 read 71,
#    0, 0, ... on the idle mini), so no single sample refuses. BEFORE samples first and takes R1 and R2 at the end of the
#    sampling. AFTER takes one sample, logs it and never refuses on it.
# L1 GPU clients (logged only): the "IOUserClientCreator" = "pid N, name" set of `ioreg -r -c IOAccelerator -l -w 0` in
#    both reads, and AFTER, what was added and removed since BEFORE.
# Every read is logged in full, one item per line, `gpu-quiet before:` or `gpu-quiet after:`, mark.sh's line with it.
# Outcomes: quiet, exit 0. BEFORE refused, exit 75 with `refused: gpu-quiet before: R<n>: <what was found>` (nothing is
# measured). AFTER refused (R1 or R2), exit 1 with `refused: gpu-quiet after: R<n>: <what was found>`, and with
# --artifacts the line written to <dir>/REFUSED: pld-exprnodes-refit refuses that directory by name, no fit reads it.
# The commands are $GQ_IOREG, $GQ_PS and $GQ_MARK where set (the script test's stubs); the job's own process is
# $GQ_JOB (default: this script's parent); the gap between samples is $GQ_SAMPLE_GAP seconds (default 0.5).
# check.sh calls this through its quiet() alone, so tools/measure's own form (--quiet-gpu) can take its place there.
set -euo pipefail
usage() { echo "usage: gpu_quiet.sh before|after <state dir> [--own-daemon <pid>]... [--artifacts <dir>]" >&2; exit 2; }
[[ $# -ge 2 && ( $1 == before || $1 == after ) ]] || usage
phase=$1 state=$2
shift 2
own_daemons=" " artifacts=
while [[ $# -gt 0 ]]; do
  case $1 in
    --own-daemon) own_daemons+="${2:?} "; shift 2 ;;
    --artifacts) artifacts=${2:?}; shift 2 ;;
    *) usage ;;
  esac
done
ioreg_cmd=${GQ_IOREG:-ioreg}
ps_cmd=${GQ_PS:-ps}
mark_cmd=${GQ_MARK:-$(dirname "${BASH_SOURCE[0]}")/../../../perf/tools/mark.sh}
job=${GQ_JOB:-$PPID}
gap=${GQ_SAMPLE_GAP:-0.5}
mkdir -p "$state"
p="gpu-quiet $phase:"
log() { echo "$p $*"; }
found=()  # "R<n>: <what>"

log "mark $("$mark_cmd" 2> /dev/null || echo 'mark.sh unreadable')"

# R3's samples first (BEFORE five, AFTER one), so R1 and R2 are read at the end of the sampling.
have_ioreg=1
command -v "$ioreg_cmd" > /dev/null || have_ioreg=0
r3=
if (( have_ioreg )); then
  n=1
  [[ $phase == before ]] && n=5
  read_util() {
    "$ioreg_cmd" -r -c IOAccelerator -d 1 -w 0 2> /dev/null | grep -o '"Device Utilization %"=[0-9]*' |
      cut -d= -f2 | sort -n | tail -1 || true
  }
  samples=()
  for ((i = 1; i <= n; i++)); do
    (( i > 1 )) && sleep "$gap"
    u=$(read_util)
    log "Device Utilization % sample $i of $n: ${u:-unreported}"
    [[ -n $u ]] && samples+=("$u")
  done
  util=
  if (( ${#samples[@]} > 0 )); then
    util=$(printf '%s\n' "${samples[@]}" | sort -n | awk '{ v[NR] = $1 } END { print v[int((NR + 1) / 2)] }')
  fi
  (( n > 1 )) && log "Device Utilization % median of ${#samples[@]} reported samples: ${util:-none}"
  if [[ $phase == before ]]; then
    if [[ -z $util ]]; then r3="R3: the accelerator reports no Device Utilization %"
    elif (( util > 5 )); then r3="R3: the GPU is ${util}% utilized (the median of ${#samples[@]} samples), above 5"; fi
  fi
fi

# The process table, and this job's own: its ancestors (from this script up) and its descendants (from the job down).
# Then R1, then R2. (awk, not bash's associative arrays: macOS's own bash is 3.2.)
"$ps_cmd" -axo pid=,ppid=,comm= 2> /dev/null > "$state/ps.$phase" || true
while IFS='|' read -r kind pid exe whose; do
  case $kind in
    own) log "own processes [$pid] own daemons [${own_daemons# }]" ;;
    palladiond)
      log "palladiond pid $pid ($exe): $whose"
      [[ $whose == foreign ]] && found+=("R1: a palladiond that is not the job's own, pid $pid ($exe)") ;;
    binary)
      log "Palladion binary pid $pid ($exe): $whose"
      [[ $whose == foreign ]] && found+=("R2: a Palladion binary is alive, pid $pid ($exe)") ;;
  esac
done < <(awk -v self=$$ -v job="$job" -v daemons="$own_daemons" '
  { pid = $1; ppid = $2; exe = $0; sub(/^[ \t]*[0-9]+[ \t]+[0-9]+[ \t]+/, "", exe)
    if (pid == "") next
    par[pid] = ppid; ex[pid] = exe; order[++n] = pid }
  END {
    x = self; while (x != "" && x != 0 && !(x in own)) { own[x] = 1; x = par[x] }
    own[job] = 1; changed = 1
    while (changed) { changed = 0; for (i = 1; i <= n; i++) { q = order[i]; if (!(q in own) && (par[q] in own) && par[q] != 0 && descend(par[q])) { own[q] = 1; changed = 1 } } }
    list = ""; for (q in own) list = list (list == "" ? "" : " ") q
    print "own|" list "||"
    split(daemons, d, " "); for (k in d) mine[d[k]] = 1
    # R1 first, then R2.
    for (i = 1; i <= n; i++) { q = order[i]; name = ex[q]; sub(/.*\//, "", name)
      if (name == "palladiond") print "palladiond|" q "|" ex[q] "|" ((q in mine) ? "the job'"'"'s own" : "foreign") }
    for (i = 1; i <= n; i++) { q = order[i]; name = ex[q]; sub(/.*\//, "", name)
      if (name == "palladiond") continue
      if (ex[q] ~ /\/build\/[^\/]+\/(bin|cpp|rust)\// || name ~ /^(pld_|pld-|graph-|palladion)/)
        print "binary|" q "|" ex[q] "|" ((q in own) ? "the job'"'"'s own" : "foreign") }
  }
  # A descendant of the job: its chain of parents reaches the job (not merely one of the ancestors).
  function descend(q,   y) { y = q; while (y != "" && y != 0) { if (y == job) return 1; y = par[y] } return 0 }
' "$state/ps.$phase")

# R3's finding, after R1's and R2's; and L1: the GPU's clients, read from IOKit's accelerators.
[[ -n $r3 ]] && found+=("$r3")
if (( ! have_ioreg )); then
  log "no $ioreg_cmd: the GPU cannot be read here"
  [[ $phase == before ]] && found+=("R3: the GPU cannot be read here (no $ioreg_cmd)")
else
  "$ioreg_cmd" -r -c IOAccelerator -l -w 0 2> /dev/null | grep -o '"IOUserClientCreator" = "pid [0-9]*, [^"]*"' |
    sed -E 's/.*"pid ([0-9]+), ([^"]*)"/\1 \2/' | sort -u > "$state/clients.$phase" || true
  while read -r line; do log "GPU client pid $line"; done < "$state/clients.$phase"
  if [[ $phase == after && -f $state/clients.before ]]; then
    while read -r line; do log "GPU client added since before: pid $line"; done < <(comm -13 "$state/clients.before" "$state/clients.after")
    while read -r line; do log "GPU client removed since before: pid $line"; done < <(comm -23 "$state/clients.before" "$state/clients.after")
  fi
fi

if (( ${#found[@]} == 0 )); then
  log "quiet"
  exit 0
fi
for f in "${found[@]}"; do echo "refused: gpu-quiet $phase: $f"; done
if [[ $phase == before ]]; then exit 75; fi
if [[ -n $artifacts ]]; then
  mkdir -p "$artifacts"
  for f in "${found[@]}"; do echo "refused: gpu-quiet $phase: $f"; done > "$artifacts/REFUSED"
fi
exit 1
