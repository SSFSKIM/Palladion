#!/usr/bin/env bash
# perf/tools/hold_clocks.sh <command> [args...] — run a command with the NVIDIA GPU's core and memory clocks held at
# their maximum, restore the driver's own control afterwards, and say on stderr which clocks the command really had.
#
# The driver lowers the clocks when the GPU has little to do. A benchmark that submits one pass, waits and looks at the
# result leaves such gaps, so its passes can run at a tenth of the speed, and a lighter arm can lose to a heavier one
# only because it lets the clock fall. Work without gaps keeps the clocks up by itself and needs none of this. Rows that
# are to show what a user gets must not hold the clocks: a product cannot.
#
# Exits 75 before running the command where the clocks cannot be held (no nvidia-smi, more than one GPU, no
# passwordless sudo). If the samples show a lower core clock while the GPU was busy, it says so; the rows are then
# not to be used as held ones.
set -uo pipefail
no() { echo "hold_clocks: $1; the command was not run" >&2; exit 75; }
[ $# -gt 0 ] || { echo "usage: hold_clocks.sh <command> [args...]" >&2; exit 2; }
max=$(nvidia-smi --query-gpu=clocks.max.sm,clocks.max.mem --format=csv,noheader,nounits 2>/dev/null) || no "no nvidia-smi"
[[ $max =~ ^([0-9]+),\ ([0-9]+)$ ]] || no "need exactly one GPU with readable maximum clocks, got '$max'"
sm=${BASH_REMATCH[1]} mem=${BASH_REMATCH[2]}
log=$(mktemp) sampler=''
restore() {
  trap - EXIT
  [ -z "$sampler" ] || { kill "$sampler"; wait "$sampler"; } 2>/dev/null
  # Both resets run whatever the other says; a clock left held would falsify the next natural row.
  sudo -n nvidia-smi -i 0 -rgc >/dev/null || echo "hold_clocks: the core clock was NOT released" >&2
  sudo -n nvidia-smi -i 0 -rmc >/dev/null || echo "hold_clocks: the memory clock was NOT released" >&2
  rm -f "$log"
}
trap restore EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
# The sampler starts first: with persistence mode off, the driver forgets the setting once nothing has the GPU open.
nvidia-smi --query-gpu=clocks.sm,clocks.mem,utilization.gpu --format=csv,noheader,nounits -lms 200 > "$log" 2>/dev/null &
sampler=$!
sudo -n nvidia-smi -i 0 -lgc "$sm,$sm" >/dev/null && sudo -n nvidia-smi -i 0 -lmc "$mem,$mem" >/dev/null ||
  no "nvidia-smi could not hold the clocks through passwordless sudo"
sleep 1  # a few samples pass before the clocks have risen
skip=$(wc -l < "$log")
status=0
"$@" || status=$?
tail -n "+$((skip + 1))" "$log" | awk -F', ' -v sm="$sm" -v mem="$mem" '
  $3 > 0 { n++; if (low == "" || $1 + 0 < low) low = $1 + 0; if (lowm == "" || $2 + 0 < lowm) lowm = $2 + 0; if ($1 + 0 < sm) below++ }
  END { printf "hold_clocks: held at %d/%d MHz (core/memory); ", sm, mem
        if (!n) print "no sample found the GPU busy"
        else printf "lowest %d/%d in %d busy samples, %d below the held core clock%s\n", low, lowm, n, below, below ? ": NOT HELD" : "" }' >&2
exit "$status"
