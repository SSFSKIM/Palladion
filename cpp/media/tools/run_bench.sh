#!/usr/bin/env bash
# FD16's media measurements (pld-media-bench) under the machine's measurement lock, validation off. Run from the
# checkout root inside tools/env (the pinned ffmpeg on PATH).
#   cpp/media/tools/run_bench.sh <out.jsonl> [build preset] [bench flags]
set -euo pipefail
out="${1:?usage: run_bench.sh <out.jsonl> [preset] [flags]}"
bin="build/${2:-release}/cpp/media/pld-media-bench"
shift $(( $# >= 2 ? 2 : 1 ))
backend=vulkan
[ "$(uname -s)" = Darwin ] && backend=metal
exec tools/measure "$bin" --backend "$backend" --out "$out" "$@"
