#!/usr/bin/env bash
# FD16's media measurements (pld-media-bench) under the machine's measurement lock, validation off. Run from the
# checkout root inside tools/env (the pinned ffmpeg on PATH).
#   cpp/media/tools/run_bench.sh <out.jsonl> [build preset] [bench flags]
set -euo pipefail
out="${1:?usage: run_bench.sh <out.jsonl> [preset] [flags]}"
bin="build/${2:-release}/cpp/media/pld-media-bench"
shift $(( $# >= 2 ? 2 : 1 ))
if [ "$(uname -s)" = Darwin ]; then
  # On the mini, lockf(1) on ~/locks/measure.lock serialises Palladion's timed runs there; this Mac, which has no such
  # file, uses the spikes' wrapper.
  lock=(lockf -k -t 7200 "$HOME/locks/measure.lock")
  [ -e "$HOME/locks/measure.lock" ] || lock=("$HOME/.local/share/palladion-spikes/measure")
  exec "${lock[@]}" "$bin" --backend metal --out "$out" "$@"
else
  exec flock -w 7200 "$HOME/locks/measure" "$bin" --backend vulkan --out "$out" "$@"
fi
