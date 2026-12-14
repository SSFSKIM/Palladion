#!/bin/bash
# C3's (a) and (c) for the thirtieth landing (C3 V7 head B), on palladion-cpu, in the foreground of an ssh session.
# (a): each tree (after c96da96a5, before 700b824ff) compiles examples/SUPPORTED's five wires with its own SDK and
# pld-measure, packages them through its own palladiond, and keys them with its own pld-ir and pld-scene at 1 and 8
# steps; the two compared on every per-frame field but the frame key. (c): the composite's five wires (compiled on the
# MacBook, copied to $O as comp_<scene>.wire) packaged through the after tree's palladiond and keyed with its tools,
# against (a)'s main keys. Each phase starts below a one-minute load of 48 (reread every 30 s), nice 10, -j 8; at
# 15:35Z whatever still runs is stopped by its own pids (from /proc/<pid>/task/*/children), never by group or name.
# Markers: $K/keys-a.done and $K/keys-c.done (exit codes; 124 when stopped at 15:35Z).
set -u
A=$HOME/c1/c3-v7-plot-reveal Bt=$HOME/c1/c3-v7-plot-reveal-before K=$HOME/c1/c3-v7-plot-reveal-b2/keys
O=$K/out
END=$(date -u -d 2026-12-14T15:35:00Z +%s)
mkdir -p "$O"
descendants() { local c; for c in $(cat /proc/"$1"/task/*/children 2>/dev/null); do descendants "$c"; echo "$c"; done; }
phase() {  # phase <name> <command...>: in the background, watched until it ends or 15:35Z
  local name=$1; shift
  while :; do l=$(cut -d' ' -f1 /proc/loadavg); awk "BEGIN{exit !($l<48)}" && break
    [ "$(date +%s)" -ge "$END" ] && { echo "$(date -u +%FT%TZ) $name: not started by 15:35Z"; return 124; }; sleep 30; done
  echo "$(date -u +%FT%TZ) $name start-load $l"
  "$@" > "$K/$name.log" 2>&1 &
  local pid=$!
  while kill -0 "$pid" 2>/dev/null; do
    if [ "$(date +%s)" -ge "$END" ]; then
      local pids="$(descendants "$pid") $pid"
      echo "$(date -u +%FT%TZ) $name: 15:35Z, stopping pids $(echo $pids)"
      for p in $pids; do kill -TERM "$p" 2>/dev/null; done
      wait "$pid" 2>/dev/null; return 124
    fi
    sleep 5
  done
  wait "$pid"; local e=$?
  echo "$(date -u +%FT%TZ) $name done $e"; tail -30 "$K/$name.log"
  return $e
}
tenv() {  # tenv <tree> <command...>: from the tree's root, its SDK, daemon and measure tool, under its tools/env
  local t=$1; shift
  ( cd "$t" && PYTHONPATH=$t/python PALLADION_DAEMON=$t/build/release/bin/palladiond \
      PALLADION_TYPESET_TOOL=$t/build/release/bin/pld-measure PALLADION_SELF_CHECK=0 nice -n 10 tools/env "$@" )
}
build_tools() {
  for t in "$A" "$Bt"; do
    echo "== $t $(cat $t/.pld-sync-commit)"
    ( cd "$t" && PALLADION_SCCACHE_NICE=10 nice -n 10 tools/env cmake --build --preset release --target pld-scene -j 8 ) || return 1
    ls -la "$t/build/release/bin/pld-scene" || return 1
  done
}
a_run() {
  build_tools || return 1
  tenv "$A" python3 "$K/pkg.py" compile "$O" head || return 2
  tenv "$Bt" python3 "$K/pkg.py" compile "$O" main || return 3
  tenv "$A" python3 "$K/keys_cmp.py" run "$O" head="$A" main="$Bt" || return 4
  tenv "$A" python3 "$K/keys_cmp.py" compare "$O" main head
}
c_run() {
  tenv "$A" python3 "$K/pkg.py" package "$O" comp head || return 2
  tenv "$A" python3 "$K/keys_cmp.py" run "$O" comp="$A" || return 4
  tenv "$A" python3 "$K/keys_cmp.py" compare "$O" main comp
}
[ "$(df -BG --output=avail "$HOME" | tail -1 | tr -dc 0-9)" -ge 55 ] || { echo "under 55 GB free"; echo 8 > "$K/keys-a.done"; exit 1; }
phase keys-a a_run; e=$?; echo $e > "$K/keys-a.done"
phase keys-c c_run; e=$?; echo $e > "$K/keys-c.done"
echo "keys job ends $(date -u +%FT%TZ)"
