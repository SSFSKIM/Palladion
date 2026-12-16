# shellcheck shell=bash
# The GPU-quiet guard. Source this file by absolute path from any lane and call gpu_quiet_read
# under the measure lock: a timed run refuses to measure while another program holds the GPU, and voids a measurement
# another program overlapped. The CPU load the scripts also check can be low while a render still holds the GPU.
# Bash 3.2. gpu_quiet_settle also waits out build load and refuses a competing CI job before a launch.
#
#   gpu_quiet_read before|after    reads the host once, prints every item as a `gpu-quiet <when>:` line; returns 0 when
#                                  quiet, 1 refused, with gpu_quiet_rule (R1, R2, R3) and gpu_quiet_found set
#   gpu_quiet_pct <text>           <text> percent-escaped as calibrate_io.h escapes a string
#
# BEFORE is read after the lock is held, right before the binary starts; AFTER right after it exits, still under the
# lock. "This job's own" processes are the calling script's ancestors and descendants (of $$).
#   R1  a palladiond that is not the job's own refuses (both reads; before R2). The job's own: its pid is
#       $gpu_quiet_daemon_pid (the one the script started), or its runtime directory (its --socket's directory) is the
#       job's $PALLADION_RUNTIME_DIR, or it is one of the job's own processes.
#   R2  any other Palladion test or render binary alive refuses (both reads): an executable under a Palladion build
#       tree's bin/, cpp/ or rust/ (<root>/build/<preset>/, whose CMakeCache.txt names the project Palladion), or whose
#       basename begins pld_, pld-, graph- or palladion, other than the job's own processes; palladiond is R1's alone.
#       Matched on the executable, never on argv: /proc/<pid>/exe on Linux; on macOS the first txt entry lsof gives the
#       process (ps's comm is argv[0]: it serves only where lsof gives none, a parenthesized short name as its
#       basename). The same executable decides what is a palladiond for R1.
#   R3  GPU busy, BEFORE only (AFTER logs it): on macOS the median of five samples, 0.5 s apart, of the largest
#       "Device Utilization %" ioreg reports, above 5 (a first read can be stale: 71 on an idle mini, then 0s); R1 and
#       R2 are read at the end of that sampling; AFTER takes one sample. A sample with no Device Utilization refuses
#       ("the GPU's utilization did not read": the mini reports it, so a missing value is a fault, never a quiet GPU).
#       On Linux any compute application on mark.sh's nvidia-smi list whose pid is not the job's own (nor its daemon);
#       where an NVIDIA device is present (/dev/nvidia0), a list that does not read (nvidia-smi missing or failing)
#       refuses ("the GPU's app list did not read"); with none, it is logged.
#   L1  on macOS, the set of IOUserClientCreator clients of the GPU, logged in both reads, AFTER with its additions and
#       removals against BEFORE. Never refuses.
# A process table that does not read (the caller's own pid is not in it), or on macOS an executable scan that failed
# (no lsof, or one with no p/n records at all), refuses as R1: nothing about R1 or R2 is known. A scan that worked but
# omits a process (one lsof cannot read) leaves that process its ps name.
# Paths in what is printed have a home directory's /Users/<name> or /home/<name> replaced by ~.
#
# PLD_GPU_QUIET_HOST, the script test's stand-in for the host's reads (gpu_quiet_host's subcommands below), is honoured
# only inside the run's TMPDIR; PLD_GPU_QUIET_SAMPLE_GAP (seconds, default 0.5) is the test's gap between samples.

gpu_quiet_root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
while [ ! -f "$gpu_quiet_root/tools/measure" ] && [ "$gpu_quiet_root" != / ]; do
  gpu_quiet_root="$(dirname "$gpu_quiet_root")"
done
gpu_quiet_daemon_pid="${gpu_quiet_daemon_pid-}"
gpu_quiet_rule="" gpu_quiet_found="" gpu_quiet_clients_before=""

# The host's reads: os; procs <the caller's pid> (a `pid ppid name` line a process: ps's comm on macOS, the executable
# on Linux); exes <the caller's pid> (macOS: lsof's txt entries, -Fpn; Linux: none); args <pid> (its argv, a word a line); ioreg-util;
# ioreg-clients; mark (perf/tools/mark.sh's line); nvidia-device (succeeds where /dev/nvidia0 exists).
gpu_quiet_host() {
  case "$1" in
    os) uname -s ;;
    procs)
      if [ "$(uname -s)" = Linux ]; then
        local d p st rest exe
        for d in /proc/[0-9]*; do
          p="${d#/proc/}"
          read -r st < "$d/stat" 2>/dev/null || continue
          rest="${st##*) }"
          set -- $rest
          exe="$(readlink "$d/exe" 2>/dev/null)" || exe='?'
          echo "$p $2 ${exe% (deleted)}"
        done
      else
        ps -axo pid=,ppid=,comm=
      fi ;;
    exes) [ "$(uname -s)" = Linux ] || { command -v lsof > /dev/null || return 127; lsof -n -d txt -Fpn 2>/dev/null; } ;;
    nvidia-device) [ -e /dev/nvidia0 ] ;;
    args)
      if [ "$(uname -s)" = Linux ]; then tr '\0' '\n' < "/proc/$2/cmdline" 2>/dev/null
      else ps -o args= -p "$2" 2>/dev/null | tr ' ' '\n'; fi ;;
    media-cpu)
      LC_ALL=C ps -axo %cpu=,comm= | LC_ALL=C awk '$NF ~ /(^|\/)mediaanalysisd$/ { cpu += $1 } END { printf "%.1f\n", cpu }' ;;
    ioreg-util) ioreg -r -c IOAccelerator -d 1 -w 0 2>/dev/null ;;
    ioreg-clients) ioreg -r -c IOAccelerator -l -w 0 2>/dev/null ;;
    mark) bash "$gpu_quiet_root/perf/tools/mark.sh" 2>/dev/null ;;
  esac
}

gpu_quiet_ask() {
  if [ -n "${PLD_GPU_QUIET_HOST-}" ] && [ -n "${TMPDIR-}" ] && [[ "$PLD_GPU_QUIET_HOST" == "${TMPDIR%/}/"* ]]; then
    "$PLD_GPU_QUIET_HOST" "$@"
  else
    gpu_quiet_host "$@"
  fi
}

gpu_quiet_path() { sed -E 's#(^|[ =(])/(Users|home)/[^/ ]+(/|$)#\1~/#g; s#(^|[ =(])/root(/|$)#\1~/#g'; }

gpu_quiet_pct() {
  printf '%s' "$1" | LC_ALL=C od -An -v -tu1 | LC_ALL=C awk '{
    for (i = 1; i <= NF; i++) { c = $i + 0
      if (c <= 32 || c >= 127 || c == 37 || c == 61 || c == 44 || c == 58 || c == 59) printf "%%%02X", c; else printf "%c", c } }'
}

# A daemon's runtime directory: the directory of its --socket.
gpu_quiet_runtime_of() {
  gpu_quiet_ask args "$1" | awk 'f { print; exit } $0 == "--socket" { f = 1; next } /^--socket=/ { sub(/^--socket=/, ""); print; exit }' |
    sed -E 's#/[^/]*$##'
}

gpu_quiet_same_dir() {
  [ -n "$1" ] && [ -n "$2" ] || return 1
  local a="${1%/}" b="${2%/}"
  [ "$a" = "$b" ] && return 0
  [ -d "$a" ] && [ -d "$b" ] && [ "$(cd "$a" && pwd -P)" = "$(cd "$b" && pwd -P)" ]
}

gpu_quiet_palladion_tree() {  # <root>/build/<preset>, a CMake build of the project Palladion
  grep -qx 'CMAKE_PROJECT_NAME:STATIC=Palladion' "$1/CMakeCache.txt" 2>/dev/null
}

# The largest "Device Utilization %" one ioreg read reports, or nothing.
gpu_quiet_util_sample() {
  gpu_quiet_ask ioreg-util | grep -oE '"Device Utilization %" ?= ?[0-9]+' | grep -oE '[0-9]+$' | LC_ALL=C sort -n | tail -1
}

gpu_quiet_read() {
  local when="$1" os table v cand kind pid own exe rt root foreign1="" foreign2="" ownpids daemons_own="" n_procs n_own
  gpu_quiet_say() { echo "gpu-quiet $when: $*" | gpu_quiet_path; }
  gpu_quiet_rule="" gpu_quiet_found=""
  os="$(gpu_quiet_ask os)"
  # macOS utilization first, so R1 and R2 are read at the end of BEFORE's sampling.
  local samples="" util="" i
  if [ "$os" = Darwin ]; then
    for i in 1 2 3 4 5; do
      [ "$when" = after ] && [ "$i" -gt 1 ] && break
      [ "$i" = 1 ] || sleep "${PLD_GPU_QUIET_SAMPLE_GAP:-0.5}"
      v="$(gpu_quiet_util_sample)"
      samples="$samples ${v:-none}"
      gpu_quiet_say "device utilization sample $i: ${v:-none reported}"
    done
    # Sum across users; an absent process is 0%, a failed read is unknown. Evidence, never a veto.
    v="$(gpu_quiet_ask media-cpu 2>/dev/null)" || v=""
    gpu_quiet_say "mediaanalysisd cpu ${v:-unknown} %"
    # A median only over samples that all read: BEFORE needs five, AFTER its one.
    if [[ " $samples " != *" none "* ]]; then
      util="$(tr ' ' '\n' <<< "$samples" | grep -E '^[0-9]+$' | LC_ALL=C sort -n | awk '{ a[NR] = $1 } END { if (NR) print a[int((NR + 1) / 2)] }')"
    fi
  fi
  table="$(gpu_quiet_ask procs "$$")" || table=""
  local exes lsof_rc=0
  exes="$(gpu_quiet_ask exes "$$")" || lsof_rc=$?
  if [ "$os" = Darwin ] && ! { grep -q '^p[0-9]' <<< "$exes" && grep -q '^n' <<< "$exes"; }; then
    # lsof exits 1 on a scan with omissions; only one that gave no records at all failed.
    local why="exit $lsof_rc, no p/n records"
    [ "$lsof_rc" = 127 ] && why="not found"
    gpu_quiet_say "the executable scan failed (lsof: $why)"
    gpu_quiet_rule=R1 gpu_quiet_found="the process table did not read (lsof: $why)"
    return 1
  fi
  # The job's own (ancestors and descendants of $$), then the candidates: `daemon|named|tree pid own executable`.
  # Each process's executable: lsof's first txt name (X lines), else ps's name, a parenthesized one as its basename.
  cand="$({ [ -z "$exes" ] || sed 's/^/X /' <<< "$exes"; printf '%s\n' "$table"; } | awk -v self="$$" '
    /^X p/ { lp = substr($0, 4); next }
    /^X n/ { if (lp != "" && !(lp in lexe)) lexe[lp] = substr($0, 4); next }
    /^X / { next }
    { line = $0; p = $1; q = $2; sub(/^[ \t]*[0-9]+[ \t]+[0-9]+[ \t]+/, "", line); if (p !~ /^[0-9]+$/) next
      if (p in lexe) line = lexe[p]
      pp[p] = q; exe[p] = line; n++ }
    END {
      if (!(self in pp)) { print "unread"; exit }
      own[self] = 1; p = self
      while ((p in pp) && pp[p] != p && !(pp[p] in own) && pp[p] != 0) { p = pp[p]; own[p] = 1 }
      d[self] = 1; changed = 1
      while (changed) { changed = 0; for (q in pp) if (!(q in d) && (pp[q] in d)) { d[q] = 1; changed = 1 } }
      for (q in d) own[q] = 1
      m = 0; for (q in own) m++
      print "count " n " " m
      for (q in own) printf "own %s\n", q
      for (q in pp) { e = exe[q]; b = e; if (b ~ /^\(.*\)$/) b = substr(b, 2, length(b) - 2); sub(/.*\//, "", b)
        o = (q in own) ? 1 : 0
        if (b == "palladiond") print "daemon " q " " o " " e
        else if (b ~ /^(pld_|pld-|graph-|palladion)/) print "named " q " " o " " e
        else if (e ~ /\/build\/[^\/]+\/(bin|cpp|rust)\//) print "tree " q " " o " " e }
    }')"
  if [ "$cand" = unread ] || [ -z "$cand" ]; then
    gpu_quiet_say "the process table did not read (this script's pid $$ is not in it)"
    gpu_quiet_rule=R1 gpu_quiet_found="the process table did not read"
    return 1
  fi
  read -r _ n_procs n_own <<< "$(grep '^count ' <<< "$cand")"
  ownpids=" $(grep '^own ' <<< "$cand" | cut -d' ' -f2 | tr '\n' ' ')"
  gpu_quiet_say "processes $n_procs, the job's own $n_own (this script $$, its ancestors and descendants)"
  # R1: every palladiond, its runtime directory and whether it is the job's own.
  while read -r kind pid own exe; do
    [ "$kind" = daemon ] || continue
    rt="$(gpu_quiet_runtime_of "$pid")"
    if [ "$own" = 1 ] || { [ -n "$gpu_quiet_daemon_pid" ] && [ "$pid" = "$gpu_quiet_daemon_pid" ]; } ||
       gpu_quiet_same_dir "$rt" "${PALLADION_RUNTIME_DIR-}"; then
      gpu_quiet_say "palladiond pid $pid the job's own: $exe, runtime directory ${rt:-unknown}"
      daemons_own="$daemons_own $pid"
    else
      gpu_quiet_say "palladiond pid $pid foreign: $exe, runtime directory ${rt:-unknown}"
      foreign1="${foreign1:+$foreign1; }palladiond pid $pid ($exe, runtime directory ${rt:-unknown})"
    fi
  done < <(grep '^daemon ' <<< "$cand")
  # R2: every other Palladion binary.
  while read -r kind pid own exe; do
    case "$kind" in named) ;; tree)
      root="$(sed -E 's#^(.*/build/[^/]+)/(bin|cpp|rust)/.*#\1#' <<< "$exe")"
      gpu_quiet_palladion_tree "$root" || continue ;;
    *) continue ;; esac
    if [ "$own" = 1 ]; then
      gpu_quiet_say "palladion binary pid $pid the job's own: $exe"
    else
      gpu_quiet_say "palladion binary pid $pid foreign: $exe"
      foreign2="${foreign2:+$foreign2; }pid $pid $exe"
    fi
  done < <(grep -E '^(named|tree) ' <<< "$cand")
  [ -n "$foreign1" ] || gpu_quiet_say "R1 clear: no foreign palladiond"
  [ -n "$foreign2" ] || gpu_quiet_say "R2 clear: no foreign Palladion binary"
  # R3 (refusing BEFORE only) and L1.
  local busy="" apps item apid mark
  if [ "$os" = Darwin ]; then
    if [ -z "$util" ]; then
      gpu_quiet_say "device utilization: none reported"
      busy="the GPU's utilization did not read"
    else
      if [ "$when" = before ]; then gpu_quiet_say "device utilization $util % (the median of$samples)"
      else gpu_quiet_say "device utilization $util %"; fi
      [ "$util" -gt 5 ] && busy="Device Utilization % $util, above 5"
    fi
    local clients
    clients="$(gpu_quiet_ask ioreg-clients | grep -oE '"IOUserClientCreator" = "pid [0-9]+, [^"]*"' |
      sed -E 's/^"IOUserClientCreator" = "(.*)"$/\1/' | LC_ALL=C sort -u)"
    if [ -z "$clients" ]; then gpu_quiet_say "gpu clients: none reported"; fi
    while IFS= read -r v; do [ -n "$v" ] && gpu_quiet_say "gpu client $v"; done <<< "$clients"
    if [ "$when" = before ]; then
      gpu_quiet_clients_before="$clients"
    else
      while IFS= read -r v; do [ -n "$v" ] && gpu_quiet_say "gpu client added $v"; done \
        < <(LC_ALL=C comm -13 <(printf '%s\n' "$gpu_quiet_clients_before") <(printf '%s\n' "$clients"))
      while IFS= read -r v; do [ -n "$v" ] && gpu_quiet_say "gpu client removed $v"; done \
        < <(LC_ALL=C comm -23 <(printf '%s\n' "$gpu_quiet_clients_before") <(printf '%s\n' "$clients"))
    fi
  else
    mark="$(gpu_quiet_ask mark)"
    gpu_quiet_say "mark $mark"
    apps="$(sed -nE 's/.* apps ([^ ]+)$/\1/p' <<< "$mark")"
    case "$apps" in
      ""|'?')
        if [ -z "$apps" ]; then gpu_quiet_say "compute apps: no nvidia-smi"; else gpu_quiet_say "compute apps: the list did not read"; fi
        if gpu_quiet_ask nvidia-device; then
          gpu_quiet_say "an NVIDIA device is present (/dev/nvidia0)"
          busy="the GPU's app list did not read"
        else
          gpu_quiet_say "no NVIDIA device (/dev/nvidia0): nothing to read"
        fi ;;
      none) gpu_quiet_say "compute apps: none" ;;
      *)
        for item in $(tr '+' ' ' <<< "$apps"); do
          apid="${item%%:*}"
          if [[ "$ownpids $daemons_own " == *" $apid "* ]]; then
            gpu_quiet_say "compute app $item the job's own"
          else
            gpu_quiet_say "compute app $item foreign"
            busy="${busy:+$busy; }compute app pid $apid (${item#*:})"
          fi
        done ;;
    esac
  fi
  if [ -n "$busy" ] && [ "$when" = after ]; then gpu_quiet_say "R3 (logged, not refused after): $busy"; busy=""; fi
  [ -n "$busy" ] || [ "$when" = after ] || gpu_quiet_say "R3 clear: the GPU is not busy"
  if [ -n "$foreign1" ]; then gpu_quiet_rule=R1 gpu_quiet_found="$foreign1"
  elif [ -n "$foreign2" ]; then gpu_quiet_rule=R2 gpu_quiet_found="$foreign2"
  elif [ -n "$busy" ]; then gpu_quiet_rule=R3 gpu_quiet_found="$busy"
  else gpu_quiet_say "quiet"; return 0; fi
  gpu_quiet_found="$(gpu_quiet_path <<< "$gpu_quiet_found")"
  return 1
}

gpu_quiet_load1() { sysctl -n vm.loadavg 2>/dev/null | awk '{print $2}'; }
gpu_quiet_low_load() { awk -v l="$1" 'BEGIN { exit !(l != "" && l + 0 < 4) }'; }
gpu_quiet_settle() {
  local l
  local wait_s="${PLD_CALIBRATE_LOAD_WAIT:-600}" waited=0
  l="$(gpu_quiet_load1)"
  until gpu_quiet_low_load "$l"; do
    if [ "$waited" -ge "$wait_s" ]; then
      echo "gpu-quiet: refused: one-minute load ${l:-unknown}, not below 4 after ${waited} s; nothing was measured" >&2
      return 75
    fi
    sleep 10; waited=$((waited + 10)); l="$(gpu_quiet_load1)"
  done
  if pgrep -f 'Runner[.]Worker' >/dev/null; then
    echo "gpu-quiet: refused: another project's CI job runs here (Runner.Worker); nothing was measured" >&2; return 75
  fi
  if pgrep -f 'tart [r]un' >/dev/null; then
    echo "gpu-quiet: refused: a CI VM runs here (tart run); nothing was measured" >&2; return 75
  fi
  echo "gpu-quiet: quiet: one-minute load $l (waited ${waited} s), no Runner.Worker, no tart run"
  if ! gpu_quiet_read before; then
    echo "gpu-quiet: refused: gpu-quiet before: $gpu_quiet_rule: $gpu_quiet_found" >&2
    echo "gpu-quiet: nothing was measured" >&2
    return 75
  fi
}
