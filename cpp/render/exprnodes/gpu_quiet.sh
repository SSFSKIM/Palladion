#!/usr/bin/env bash
# The GPU-quiet guard of the n4-expr timed modes (check.sh's calibrate, sweep and judge), N3's settled rule text: two
# reads, both under the measure lock, BEFORE right before the measuring binary starts and AFTER right after it exits.
#   gpu_quiet.sh before|after <state dir> [--own-daemon <pid>]... [--artifacts <dir>]
# R1 foreign daemon (both reads): a palladiond that is not the job's own (--own-daemon: the one the job started, or
#    whose runtime directory is the job's PALLADION_RUNTIME_DIR; the caller finds it). Checked before R2. A process
#    table that does not hold this script's own pid did not read: refused as R1.
# R2 foreign Palladion binary (both reads): any other Palladion test or render binary alive, palladiond left to R1: a
#    process whose executable (never its argv; macOS the first txt name of `lsof -d txt -Fpn`, else ps's comm with a
#    "(name)" fallback taken as a basename; Linux /proc/<pid>/exe; the tree from ps's pid and ppid) lies under
#    <root>/build/<preset>/(bin|cpp|rust)/ where <root>/build/<preset>/CMakeCache.txt holds
#    CMAKE_PROJECT_NAME:STATIC=Palladion (a dependency install or another project's tree does not count), or whose
#    basename begins pld_, pld-, graph- or palladion; this job's own ancestors and descendants excluded.
# R3 GPU busy (BEFORE only). macOS: the median of five samples, 0.5 s apart, each the largest "Device Utilization %"
#    over every accelerator of `ioreg -r -c IOAccelerator -d 1 -w 0`, above 5 (every sample logged; the first can be
#    stale: C11 read 71, 0, 0, ... on the idle mini); no utilization read refuses. Linux: where /dev/nvidia0 exists, an
#    app of `nvidia-smi --query-compute-apps` that is not the job's own (its daemon, ancestors or descendants); an app
#    list that does not read refuses; no NVIDIA device is logged and never refuses. BEFORE samples first and reads R1
#    and R2 at the end of the sampling. AFTER reads once, logs it and never refuses on R3.
# M1 mediaanalysisd's CPU share (macOS, logged only, both reads): the sum of `ps -axo %cpu=,comm=` over its processes.
# L1 GPU clients (macOS, logged only): the "IOUserClientCreator" = "pid N, name" set of
#    `ioreg -r -c IOAccelerator -l -w 0` in both reads, and AFTER, what was added and removed since BEFORE.
# Every read is logged in full, one item per line, `gpu-quiet before:` or `gpu-quiet after:`, mark.sh's line with it.
# Outcomes: quiet, exit 0. BEFORE refused, exit 75 with `refused: gpu-quiet before: R<n>: <what was found>` (nothing is
# measured). AFTER refused (R1 or R2), exit 1 with `refused: gpu-quiet after: R<n>: <what was found>`, and with
# --artifacts the lines written to <dir>/REFUSED: pld-exprnodes-refit refuses that directory by name, no fit reads it;
# where REFUSED will not write, the directory's files are removed. On macOS an executable scan that failed (no lsof, or
# no p/n records at all) refuses as R1, "the process table did not read"; one that omits a process leaves it its ps name.
# The script test's stubs: $GQ_IOREG, $GQ_PS, $GQ_LSOF, $GQ_MARK, $GQ_NVSMI (commands), $GQ_OS (uname -s), $GQ_NVDEV (the device
# node, /dev/nvidia0), $GQ_EXE (Linux: prints a pid's executable). The job's own process is $GQ_JOB (default: this
# script's parent); the gap between samples is $GQ_SAMPLE_GAP seconds (default 0.5).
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
os=${GQ_OS:-$(uname -s)}
ioreg_cmd=${GQ_IOREG:-ioreg}
ps_cmd=${GQ_PS:-ps}
lsof_cmd=${GQ_LSOF:-lsof}
nvsmi_cmd=${GQ_NVSMI:-nvidia-smi}
nvdev=${GQ_NVDEV:-/dev/nvidia0}
mark_cmd=${GQ_MARK:-$(dirname "${BASH_SOURCE[0]}")/../../../perf/tools/mark.sh}
job=${GQ_JOB:-$PPID}
gap=${GQ_SAMPLE_GAP:-0.5}
mkdir -p "$state"
p="gpu-quiet $phase:"
log() { echo "$p $*"; }
found=()  # "R<n>: <what>"
scan_failed=
exe_of() { if [[ -n ${GQ_EXE-} ]]; then "$GQ_EXE" "$1"; else readlink "/proc/$1/exe" 2> /dev/null || true; fi; }

log "mark $("$mark_cmd" 2> /dev/null || echo 'mark.sh unreadable')"

# R3's samples first (macOS: BEFORE five, AFTER one), so R1 and R2 are read at the end of the sampling.
r3=
if [[ $os == Darwin ]]; then
  n=1
  [[ $phase == before ]] && n=5
  read_util() {  # the largest over every accelerator
    command -v "$ioreg_cmd" > /dev/null || return 0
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
  # mediaanalysisd's CPU share, summed over its processes (every user's), in both reads: evidence beside the samples,
  # never a veto. None running is 0.0; a table that does not read is unknown.
  media=$("$ps_cmd" -axo %cpu=,comm= 2> /dev/null |
    LC_ALL=C awk '$NF ~ /(^|\/)mediaanalysisd$/ { cpu += $1 } END { printf "%.1f\n", cpu }') || media=
  log "mediaanalysisd cpu ${media:-unknown} %"
  if [[ $phase == before ]]; then
    if [[ -z $util ]]; then r3="R3: the GPU's utilization did not read"
    elif (( util > 5 )); then r3="R3: the GPU is ${util}% utilized (the median of ${#samples[@]} samples), above 5"; fi
  fi
fi

# The process table: "pid ppid executable" lines. macOS's ps reports the executable as comm; Linux's /proc/<pid>/exe.
if [[ $os == Darwin ]]; then
  # ps's comm is argv[0] (relative or altered where the launcher set it so, or "(name)" where the arguments do not
  # read): the executable is the first txt name lsof gives the pid, comm (its parentheses dropped) where lsof has none.
  # A scan that failed (no lsof, or one that gave no p/n records at all) leaves R1 and R2 unknown: refused as R1 below.
  # lsof exits 1 on a scan with omissions (a process it cannot read keeps its ps name); that is no failure.
  lsof_rc=0
  if command -v "$lsof_cmd" > /dev/null; then
    "$lsof_cmd" -d txt -Fpn > "$state/lsof.$phase" 2> /dev/null || lsof_rc=$?
  else
    lsof_rc=127
    : > "$state/lsof.$phase"
  fi
  if ! { grep -q '^p[0-9]' "$state/lsof.$phase" && grep -q '^n' "$state/lsof.$phase"; }; then
    scan_why="exit $lsof_rc, no p/n records"
    (( lsof_rc == 127 )) && scan_why="not found"
    log "the executable scan failed (lsof: $scan_why)"
    scan_failed="the process table did not read (lsof: $scan_why)"
  fi
  awk '/^p/ { pid = substr($0, 2); next }
    /^n/ && pid != "" && !(pid in seen) { seen[pid] = 1; print pid " " substr($0, 2) }' "$state/lsof.$phase" > "$state/exe.$phase"
  "$ps_cmd" -axo pid=,ppid=,comm= 2> /dev/null | awk -v exes="$state/exe.$phase" '
    BEGIN { while ((getline line < exes) > 0) { q = line; sub(/ .*/, "", q); e = line; sub(/^[0-9]+ /, "", e); x[q] = e } }
    { pid = $1; ppid = $2; c = $0; sub(/^[ \t]*[0-9]+[ \t]+[0-9]+[ \t]+/, "", c)
      if (pid in x) c = x[pid]; else if (c ~ /^\(.*\)$/) c = substr(c, 2, length(c) - 2)
      print pid " " ppid " " c }' > "$state/ps.$phase" || true
else
  "$ps_cmd" -eo pid=,ppid=,comm= 2> /dev/null | while read -r pid ppid comm; do
    e=$(exe_of "$pid")
    echo "$pid $ppid ${e:-$comm}"
  done > "$state/ps.$phase" || true
fi
# This job's own (its ancestors from this script up, its descendants from the job down), then R1, then R2's candidates.
# (awk, not bash's associative arrays: macOS's own bash is 3.2.)
own_pids=" "
table_read=0
while IFS='|' read -r kind pid exe whose; do
  case $kind in
    self) table_read=1 ;;
    own) own_pids+="$pid "; log "own processes [$pid] own daemons [${own_daemons# }]" ;;
    palladiond)
      log "palladiond pid $pid ($exe): $whose"
      [[ $whose == foreign ]] && found+=("R1: a palladiond that is not the job's own, pid $pid ($exe)") ;;
    binary)
      # By basename, or under a build tree whose CMakeCache names the Palladion project.
      name=${exe##*/}
      counts=0
      case $name in pld_* | pld-* | graph-* | palladion*) counts=1 ;; esac
      if (( ! counts )) && [[ $exe =~ ^(.*/build/[^/]+)/(bin|cpp|rust)/ ]] &&
        grep -qx 'CMAKE_PROJECT_NAME:STATIC=Palladion' "${BASH_REMATCH[1]}/CMakeCache.txt" 2> /dev/null; then
        counts=1
      fi
      (( counts )) || continue
      log "Palladion binary pid $pid ($exe): $whose"
      [[ $whose == foreign ]] && found+=("R2: a Palladion binary is alive, pid $pid ($exe)") ;;
  esac
done < <(awk -v self=$$ -v job="$job" -v daemons="$own_daemons" '
  { pid = $1; ppid = $2; exe = $0; sub(/^[ \t]*[0-9]+[ \t]+[0-9]+[ \t]+/, "", exe)
    if (pid == "") next
    par[pid] = ppid; ex[pid] = exe; order[++n] = pid }
  END {
    if (self in par) print "self|||"
    x = self; while (x != "" && x != 0 && !(x in own)) { own[x] = 1; x = par[x] }
    own[job] = 1; changed = 1
    while (changed) { changed = 0; for (i = 1; i <= n; i++) { q = order[i]; if (!(q in own) && (par[q] in own) && par[q] != 0 && descend(par[q])) { own[q] = 1; changed = 1 } } }
    list = ""; for (q in own) list = list (list == "" ? "" : " ") q
    print "own|" list "||"
    split(daemons, d, " "); for (k in d) mine[d[k]] = 1
    # R1 first, then R2 (palladiond is R1s alone).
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
if (( ! table_read )); then
  log "the process table holds no pid $$ (this script's)"
  found=("R1: the process table did not read" ${found[@]+"${found[@]}"})
elif [[ -n $scan_failed ]]; then
  found=("R1: $scan_failed" ${found[@]+"${found[@]}"})
fi

# Linux's R3: the NVIDIA device's compute apps, the job's own (its daemon, its processes) excepted.
if [[ $os != Darwin ]]; then
  if [[ ! -e $nvdev ]]; then
    log "no NVIDIA device ($nvdev): R3 not read"
  elif ! apps=$("$nvsmi_cmd" --query-compute-apps=pid,process_name --format=csv,noheader 2> /dev/null); then
    log "the GPU's app list did not read ($nvsmi_cmd)"
    [[ $phase == before ]] && r3="R3: the GPU's app list did not read"
  else
    others=
    while IFS=', ' read -r apid aname; do
      [[ -z $apid ]] && continue
      whose=foreign
      [[ $own_daemons == *" $apid "* || $own_pids == *" $apid "* ]] && whose="the job's own"
      log "GPU app pid $apid ($aname): $whose"
      [[ $whose == foreign ]] && others+="${others:+, }pid $apid ($aname)"
    done <<< "$apps"
    [[ $phase == before && -n $others ]] && r3="R3: the GPU runs another app, $others"
  fi
fi

# R3's finding, after R1's and R2's; and L1: the GPU's clients, read from IOKit's accelerators.
[[ -n $r3 ]] && found+=("$r3")
if [[ $os == Darwin ]] && command -v "$ioreg_cmd" > /dev/null; then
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
  # The measurement is void. A REFUSED that will not write (a full disk) must leave nothing a refit can fit: every file
  # of the directory is removed.
  if mkdir -p "$artifacts" 2> /dev/null &&
     { for f in "${found[@]}"; do echo "refused: gpu-quiet $phase: $f"; done; } 2> /dev/null > "$artifacts/REFUSED"; then
    :
  elif rm -f "$artifacts"/* 2> /dev/null && [[ -z $(ls -A "$artifacts" 2> /dev/null) ]]; then
    echo "gpu-quiet $phase: REFUSED did not write: the artifacts were removed"
  else
    echo "gpu-quiet $phase: REFUSED did not write and the artifacts could not be removed: they are no measurement"
  fi
fi
exit 1
