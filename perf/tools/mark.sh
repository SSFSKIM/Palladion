#!/usr/bin/env bash
# perf/tools/mark.sh — one line of what else the machine was doing, for a timed row's record: the time, the seconds
# since boot (rows of one boot count up together), the load average; on Linux the processor ticks the hypervisor
# gave to others (steal) of all ticks, both cumulative, with the CPU count (a row's share is the difference of two
# lines); and where nvidia-smi is, the GPU's utilisation and memory with the processes on it (pid, short name, MiB).
# Read before a row starts and after it ends, never while it runs: a sampler would be load of its own. A tenant on
# the same physical GPU is not visible from inside a rented instance; that case shows only in a row's own figures.
# On Metal record utilization and client pids (not names). Ordinary desktop clients
# are expected. Only --before and --after judge the stamp; plain reads never refuse.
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
  stamp before || exit $?
  status=0
  "$@" || status=$?
  stamp after || { refusal=$?; [ "$status" -ne 0 ] || status=$refusal; }
  exit "$status"
fi
case "$edge" in ''|--before|--after) ;; *) echo "unknown stamp mode: $edge" >&2; exit 2;; esac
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
# Read executable names, never arguments. The guarded command must start and
# finish its private daemons between the two edges.
pld=$(ps -axo pid=,comm= | awk '
  $1 ~ /^[0-9]+$/ {
    seen=1; pid=$1; sub(/^[[:space:]]*[0-9]+[[:space:]]+/, ""); sub(/^.*\//, "")
    if ($0 ~ /^(palladiond?|pld[-_][[:alnum:]_-]+|graph-check|graph-cost-coldcache)$/) {
      printf "%s%s:%s", sep, pid, $0; sep="+"
    }
  }
  END { if (!seen) exit 1; if (!sep) print "none" }') || pld='?'
reason=''
if [ "$(uname -s)" = Darwin ]; then
  # One snapshot; retain the highest device load and unique client pids.
  metal=$(ioreg -r -c IOAccelerator -l -w 0 | awk '
    match($0, /"Device Utilization %"[[:space:]]*=[[:space:]]*[0-9]+/) {
      n=substr($0,RSTART,RLENGTH); sub(/^.*=/,"",n)
      if (!seen || n+0>peak) peak=n+0
      seen=1
    }
    /"IOUserClientCreator" = "pid [0-9]+,/ {
      sub(/^.*"pid /,""); sub(/,.*/,"")
      if (!client[$0]++) ids=ids (ids ? "+" : "") $0
    }
    END { print (seen ? peak : "?"), (ids ? ids : "none") }') || metal='? ?'
  util=${metal%% *}
  gpu="gpu $util clients ${metal#* }"
  if [ "$edge" = --before ] && { [ "$util" = '?' ] || [ "$util" -gt 5 ]; }; then
    reason="Metal utilization $util (need <=5%)"
  fi
elif command -v nvidia-smi > /dev/null; then
  # A query that fails reads "?", so an empty list ("none") is a list that was read.
  if g=$(nvidia-smi --query-gpu=utilization.gpu,memory.used --format=csv,noheader,nounits 2> /dev/null); then
    g=$(echo "$g" | tr -d ' ' | paste -sd'+' -)
  else
    g='?'
  fi
  if raw=$(nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits 2> /dev/null); then
    a=$(echo "$raw" | tr -d ' ' | while IFS=, read -r pid mib; do
      [ -n "$pid" ] && echo "$pid:$(ps -o comm= -p "$pid" 2> /dev/null || echo '?'):$mib"; done | paste -sd'+' -)
    a=${a:-none}
  else
    a='?'
  fi
  gpu="gpu $g apps $a"
  if [ "$a" != none ] || [ "$g" = '?' ] || [ -z "$g" ]; then reason="GPU in use or unreadable"; fi
else
  gpu="gpu -"
  reason="no GPU probe"
fi
echo "$now up $up load $load $cpu pld $pld $gpu"
if [ -n "$edge" ]; then
  if [ "$pld" != none ]; then reason="Palladion processes: $pld"; fi
  if [ -n "$reason" ]; then echo "refused $edge: $reason" >&2; exit 76; fi
fi
