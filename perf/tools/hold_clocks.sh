#!/usr/bin/env bash
# perf/tools/hold_clocks.sh <command> [args...] — run a command with the NVIDIA GPU's core and memory clocks held at
# their maximum, restore the driver's own control afterwards, and say on stderr which clocks the command really had.
#
# The driver lowers the clocks when the GPU has little to do. A benchmark that submits one pass, waits and looks at the
# result leaves such gaps, so its passes can run at a tenth of the speed, and a lighter arm can lose to a heavier one
# only because it lets the clock fall. Work without gaps keeps the clocks up by itself and needs none of this. Rows that
# are to show what a user gets must not hold the clocks: a product cannot.
#
# PALLADION_HOLD_MHZ: another core clock, for a card that its power limit keeps under its highest one while it is busy (an
# L4 holds about 1200 MHz under any load). Say it with the numbers.
#
# Exits 75 before running the command where the clocks cannot be held (no nvidia-smi, more than one GPU, no
# passwordless sudo). The last line says HELD, NOT HELD (a clock was lower while the GPU was busy) or NOT VERIFIED (no
# sample found the GPU busy); only HELD rows are held ones. A successful command still fails (1) if the clocks could not
# be released, because the next natural row would then be false.
set -uo pipefail
no() { echo "hold_clocks: $1; the command was not run" >&2; exit 75; }
[ $# -gt 0 ] || { echo "usage: hold_clocks.sh <command> [args...]" >&2; exit 2; }
max=$(nvidia-smi --query-gpu=clocks.max.sm,clocks.max.mem --format=csv,noheader,nounits 2>/dev/null) || no "no nvidia-smi"
[[ $max =~ ^([0-9]+),\ ([0-9]+)$ ]] || no "need exactly one GPU with readable maximum clocks, got '$max'"
sm=${PALLADION_HOLD_MHZ:-${BASH_REMATCH[1]}} mem=${BASH_REMATCH[2]}
log=$(mktemp) sampler='' child=''
reset() {
  local rc=0
  sudo -n nvidia-smi -i 0 -rgc >/dev/null || { echo "hold_clocks: the core clock was NOT released" >&2; rc=1; }
  sudo -n nvidia-smi -i 0 -rmc >/dev/null || { echo "hold_clocks: the memory clock was NOT released" >&2; rc=1; }
  return "$rc"
}
finish() {
  local status=$?
  trap - EXIT
  trap '' INT TERM HUP  # ignored by the resets too, so nothing ends the script between them
  [ -z "$sampler" ] || { kill "$sampler"; wait "$sampler"; } 2>/dev/null
  reset || [ "$status" -ne 0 ] || status=1
  rm -f "$log"  # last: tells the guard below that the clocks are released
  exit "$status"
}
stop() { [ -z "$child" ] || { kill -TERM "$child"; wait "$child"; } 2>/dev/null; exit "$1"; }
trap finish EXIT
trap 'stop 130' INT
trap 'stop 143' TERM
trap 'stop 129' HUP
# The sampler starts first: with persistence mode off, the driver forgets the setting once nothing has the GPU open.
nvidia-smi --query-gpu=clocks.sm,clocks.mem,utilization.gpu --format=csv,noheader,nounits -lms 200 > "$log" 2>/dev/null &
sampler=$!
# SIGKILL runs no trap: a guard in a session of its own outlives this script and then ends the sampler and releases the clocks.
# It gets `reset` as text: an exported function is lost if a POSIX shell stands between, and `reset` is also a program.
setsid bash -c "$(declare -f reset)"'
while kill -0 "$1" 2>/dev/null; do sleep 0.5; done; [ ! -e "$2" ] || { kill "$3"; reset; rm -f "$2"; }' \
  guard "$$" "$log" "$sampler" </dev/null >/dev/null 2>&1 &
if ! sudo -n nvidia-smi -i 0 -lgc "$sm,$sm" >/dev/null || ! sudo -n nvidia-smi -i 0 -lmc "$mem,$mem" >/dev/null; then
  no "nvidia-smi could not hold the clocks through passwordless sudo"
fi
sleep 1  # a few samples pass before the clocks have risen
skip=$(wc -l < "$log")
status=0
"$@" <&0 &  # in the background, so that a signal is acted on at once and not after the command
child=$!
wait "$child" || status=$?
child=''
alive=1; kill -0 "$sampler" 2>/dev/null || alive=0
tail -n "+$((skip + 1))" "$log" | awk -F', ' -v sm="$sm" -v mem="$mem" -v alive="$alive" '
  $3 > 0 { n++; if (low == "" || $1 + 0 < low) low = $1 + 0; if (lowm == "" || $2 + 0 < lowm) lowm = $2 + 0
           if ($1 + 0 < sm || $2 + 0 < mem) below++ }
  END { printf "hold_clocks: asked for %d/%d MHz (core/memory); ", sm, mem
        if (!alive) print "the sampler died: NOT VERIFIED"
        else if (!n) print "no sample found the GPU busy: NOT VERIFIED"
        else printf "lowest %d/%d in %d busy samples, %d below: %s\n", low, lowm, n, below, below ? "NOT HELD" : "HELD" }' >&2
exit "$status"
