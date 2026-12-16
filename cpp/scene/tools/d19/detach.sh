#!/bin/bash
# Starts a command detached in a session of its own (no terminal, immune to the ssh session's
# hangup), its output to <log>, and prints its pid, which leads that session: `kill -- -PID` stops
# it and its children and nothing else. macOS has no setsid(1); perl's POSIX::setsid serves both.
#   bash cpp/scene/tools/d19/detach.sh <log> <command>...
set -u
log=$1; shift
nohup perl -MPOSIX -e 'POSIX::setsid() or die "setsid: $!\n"; exec @ARGV or die "exec: $!\n"' "$@" > "$log" 2>&1 < /dev/null &
pid=$!
sleep 1
if kill -0 "$pid" 2>/dev/null; then echo "detached pid $pid, log $log"; else echo "detach: pid $pid ended at once:"; cat "$log"; exit 1; fi
