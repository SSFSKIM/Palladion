#!/usr/bin/env bash
# Runs timepin_sdk.py once on palladion-cpu at the checkout ~/c1/v10-s48 (synced at the landed main), detached, under
# the host's start rule (one-minute load below 48), at nice 10, with its own daemon runtime directory.
set -u
D="$(cd "$(dirname "$0")" && pwd)"
L=$(cut -d' ' -f1 /proc/loadavg)
if awk -v l="$L" 'BEGIN{exit !(l>=48)}'; then echo "load $L: not started" > "$D/timepin_sdk.done"; exit 3; fi
echo "start $(date -u +%FT%TZ) load $L commit $(cat "$HOME/c1/v10-s48/.pld-sync-commit")" > "$D/timepin_sdk.start"
mkdir -p "$D/rt" && cd "$HOME/c1/v10-s48" && PALLADION_RUNTIME_DIR="$D/rt" PALLADION_PLD_IR="$HOME/c1/v10-s48/build/release/cpp/ir/pld-ir" \
  nice -n 10 tools/env python3 "$D/timepin_sdk.py" "$D/timepin_sdk.jsonl" 2> "$D/timepin_sdk.err"
echo "exit $? $(date -u +%FT%TZ)" > "$D/timepin_sdk.done"
