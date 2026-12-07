#!/usr/bin/env bash
# FD16's media measurements (pld-media-bench) under the machine's measurement lock, validation off. Run from the
# checkout root inside tools/env (the pinned ffmpeg on PATH).
#   cpp/media/tools/run_bench.sh <out.jsonl> [build preset] [bench flags]
set -euo pipefail
out="${1:?usage: run_bench.sh <out.jsonl> [preset] [flags]}"
bin="build/${2:-release}/cpp/media/pld-media-bench"
shift $(( $# >= 2 ? 2 : 1 ))
if [ "$(uname -s)" = Darwin ]; then
  # The mini's lock is the script ~/locks/measure (an flock on ~/locks/measure.lock); this Mac's is the spikes' one.
  lock="$HOME/locks/measure"
  [ -x "$lock" ] || lock="$HOME/.local/share/palladion-spikes/measure"
  exec "$lock" "$bin" --backend metal --out "$out" "$@"
else
  exec flock -w 7200 "$HOME/locks/measure" "$bin" --backend vulkan --out "$out" "$@"
fi
