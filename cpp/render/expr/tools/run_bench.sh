#!/usr/bin/env bash
# FD16's timed run of pld-expr-bench under the machine's measurement lock (the mini: ~/locks/measure.lock through lockf,
# which serialises Palladion's timed runs there; the L4: ~/locks/measure through flock), with no shader cache of
# the driver's to serve an edit. Run from the checkout root inside tools/env.
#   cpp/render/expr/tools/run_bench.sh <out.jsonl> [build preset] [bench flags]
set -euo pipefail
out="${1:?usage: run_bench.sh <out.jsonl> [preset] [flags]}"
bin="build/${2:-release}/cpp/render/expr/pld-expr-bench"
shift $(( $# >= 2 ? 2 : 1 ))
mkdir -p "$HOME/locks"
if [ "$(uname -s)" = Darwin ]; then
  exec lockf -k -t 3600 "$HOME/locks/measure.lock" "$bin" --backend metal --out "$out" "$@"
else
  export __GL_SHADER_DISK_CACHE=0
  exec flock -w 3600 "$HOME/locks/measure" "$bin" --backend vulkan --out "$out" "$@"
fi
