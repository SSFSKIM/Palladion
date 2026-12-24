#!/usr/bin/env bash
# perf/tools/mark.sh — one line of what else the machine was doing, for a timed row's record: the time, the seconds
# since boot (rows of one boot count up together), the load average; on Linux the processor ticks the hypervisor
# gave to others (steal) of all ticks, both cumulative, with the CPU count (a row's share is the difference of two
# lines); and where nvidia-smi is, the GPU's utilisation and memory with the processes on it (pid, short name, MiB).
# Read before a row starts and after it ends, never while it runs: a sampler would be load of its own. A tenant on
# the same physical GPU is not visible from inside a rented instance; that case shows only in a row's own figures.
# On Metal record utilization and client pids (not names). Ordinary desktop clients
# are expected. --before checks initial utilization and competition. --edge
# (inside a sitting) and --after check competition only: the utilization
# may be our own. Plain reads record without refusing.
set -uo pipefail
edge=${1:-}
if [ "$edge" = --guard ]; then
  shift
  stamp() {
    local sample rc=0
    sample=$("$0" "--$1") || rc=$?
    echo "tools/measure $1: $sample" >&2
    return "$rc"
  }
  stamp before || exit 75
  # Never rely on being able to write a refusal *after* the experiment:
  # a full disk or interrupted process must not leave usable-looking rows.
  marker=''
  if [ -n "${PALLADION_ARTIFACTS:-}" ]; then
    marker="$PALLADION_ARTIFACTS/gpu-quiet.refused"
    (set -C; echo 'incomplete or refused GPU measurement; see gate log' > "$marker") || exit 75
  fi
  status=0
  "$@" || status=$?
  stamp after || exit 1
  if [ "$status" -eq 0 ] && [ -n "$marker" ]; then rm -- "$marker" || exit 1; fi
  exit "$status"
fi
case "$edge" in ''|--before|--after|--edge) ;; *) echo "unknown stamp mode: $edge" >&2; exit 2;; esac
now=$(date -u +%Y-%m-%dT%H:%M:%SZ)
if [ -r /proc/uptime ]; then
  up=$(cut -d. -f1 /proc/uptime)
else
  boot=$(sysctl -n kern.boottime | sed -E 's/.*[{ ]sec = ([0-9]+).*/\1/')
  up=$(( $(date +%s) - boot ))
fi
if [ -r /proc/loadavg ]; then load=$(cut -d' ' -f1-3 /proc/loadavg); else load=$(sysctl -n vm.loadavg | tr -d '{}' | xargs); fi
if [ -r /proc/stat ]; then
  # user nice system idle iowait irq softirq steal (guest time is inside user already)
  cpu="$(awk '/^cpu /{s=0; for(i=2;i<=9;i++) s+=$i; print "steal " $9 " of " s; exit}' /proc/stat) cpus $(nproc)"
else
  cpu="steal -"
fi
reason=''
comm='comm'
if [ "$(uname -s)" = Darwin ]; then
  # Darwin ps(1): comm may come from the argument vector. ucomm is
  # the kernel accounting name, truncated to 16 bytes on this platform.
  comm=ucomm
  # Use shallow reads for the first four samples, and one full read
  # to record the client set at the boundary.
  metal_sample() {
    ioreg -r -c IOAccelerator "$@" -w 0 | awk '
    match($0, /"Device Utilization %"[[:space:]]*=[[:space:]]*[0-9]+/) {
      n=substr($0,RSTART,RLENGTH); sub(/^.*=/,"",n)
      if (!seen || n+0>peak) peak=n+0
      seen=1
    }
    /"IOUserClientCreator" = "pid [0-9]+,/ {
      sub(/^.*"pid /,""); sub(/,.*/,"")
      if (!client[$0]++) ids=ids (ids ? "+" : "") $0
    }
    END { print (seen && peak <= 100 ? peak : "?"), (ids ? ids : "none") }'
  }
  samples=''
  if [ "$edge" = --before ]; then
    for _ in 1 2 3 4; do
      metal=$(metal_sample -d 1) || metal='? ?'
      samples="$samples${metal%% *},"
      sleep 0.5 || exit 76
    done
  fi
  metal=$(metal_sample -l) || metal='? ?'
  util=${metal%% *}
  gpu="gpu $util clients ${metal#* }"
  if [ "$util" = '?' ]; then reason="Metal utilization unreadable"; fi
  if [ "$edge" = --before ]; then
    samples="$samples$util"
    median=$(echo "$samples" | tr ',' '\n' | sort -n | sed -n 3p)
    gpu="samples $samples median $median $gpu"
    if [[ "$samples" = *'?'* ]] || [ "$median" -gt 5 ]; then
      reason="Metal samples $samples (need five readings and median <=5%)"
    fi
  fi
elif command -v nvidia-smi > /dev/null; then
  # A query that fails reads "?", so an empty list ("none") is a list that was read.
  # The lock changes hands the moment a job ends, and the driver's utilization is an average over what was still
  # running then: before a start, wait up to ten seconds for a number to come down. A tenant's stays up.
  for _ in 1 2 3 4 5 6 7 8 9 10; do
    if g=$(nvidia-smi --query-gpu=utilization.gpu,memory.used --format=csv,noheader,nounits 2> /dev/null); then
      g=$(echo "$g" | tr -d ' ' | paste -sd'+' -)
    else
      g='?'
    fi
    if [ "$edge" != --before ] || ! [[ "+$g" =~ \+([6-9]|[1-9][0-9]+), ]]; then break; fi
    sleep 1 || exit 76
  done
  if raw=$(nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits 2> /dev/null); then
    a=$(echo "$raw" | tr -d ' ' | while IFS=, read -r pid mib; do
      [ -n "$pid" ] && echo "$pid:$(ps -o comm= -p "$pid" 2> /dev/null || echo '?'):$mib"; done | paste -sd'+' -)
    a=${a:-none}
  else
    a='?'
  fi
  gpu="gpu $g apps $a"
  if [ "$a" != none ] || [ "$g" = '?' ] || [ -z "$g" ]; then
    reason="GPU in use or unreadable"
  else
    # A graphics client need not appear in the compute-process list.
    echo "$g" | tr '+' '\n' | awk -F, -v edge="$edge" '
      NF != 2 || $1 !~ /^[0-9]+$/ || $1+0 > 100 || (edge == "--before" && $1+0 > 5) {exit 1}' ||
      reason="NVIDIA utilization unreadable or busy at startup"
  fi
else
  gpu="gpu -"
  reason="no GPU probe"
fi
# Read executable names, never arguments. The guarded command must start and
# finish its private daemons between the two edges.
names() {
  ps -axo "pid=,$comm=" | awk '
  $1 ~ /^[0-9]+$/ {
    seen=1; pid=$1; sub(/^[[:space:]]*[0-9]+[[:space:]]+/, ""); sub(/^.*\//, "")
    if ($0 ~ /^(palladiond?|pld[-_][[:alnum:]_-]+|graph-check|graph-cost-[[:alnum:]_-]+)$/) print pid ":" $0
  }
  END { if (!seen) exit 1 }'
}
# A host may make others' builds and suites stand still while a guarded command holds the lock: they are put into the
# control group palladion-builds, which is then frozen. A frozen process takes no processor time and gives the GPU no
# new work (one with the GPU open is refused above all the same), so it is counted (stopped) and refuses nothing. The
# host notices the lock within a second or two: before a start, give those of the group that still run five to stop.
stopped=0
for _ in 1 2 3 4 5 6; do
  all=$(names) || { pld='?'; break; }
  pld='' stopped=0 stopping=''
  for p in $all; do
    group=$(cat "/proc/${p%%:*}/cgroup" 2> /dev/null) || group=''
    group=${group#0::}
    if [ -n "$group" ] && [[ $(cat "/sys/fs/cgroup$group/cgroup.events" 2> /dev/null) = *'frozen 1'* ]]; then
      stopped=$((stopped + 1))
      continue
    fi
    if [ "$group" = /palladion-builds ]; then stopping=1; fi
    pld="$pld${pld:++}$p"
  done
  if [ "$edge" != --before ] || [ -z "$stopping" ]; then break; fi
  sleep 1 || exit 76
done
pld=${pld:-none}
if [ "$stopped" -gt 0 ]; then cpu="$cpu stopped $stopped"; fi
echo "$now up $up load $load $cpu pld $pld $gpu"
if [ -n "$edge" ]; then
  if [ "$pld" != none ]; then reason="Palladion processes: $pld"; fi
  if [ -n "$reason" ]; then
    echo "refused $edge: $reason" >&2
    exit 76
  fi
fi
