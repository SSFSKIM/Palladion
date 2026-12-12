#!/usr/bin/env bash
# perf/tools/mark.sh — one line of what else the machine was doing, for a timed row's record: the time, the seconds
# since boot (rows of one boot count up together), the load average; on Linux the processor ticks the hypervisor
# gave to others (steal) of all ticks, both cumulative, with the CPU count (a row's share is the difference of two
# lines); and where nvidia-smi is, the GPU's utilisation and memory with the processes on it (pid, short name, MiB).
# Read before a row starts and after it ends, never while it runs: a sampler would be load of its own. A tenant on
# the same physical GPU is not visible from inside a rented instance; that case shows only in a row's own figures.
set -u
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
if command -v nvidia-smi > /dev/null; then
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
else
  gpu="gpu -"
fi
echo "$now up $up load $load $cpu $gpu"
