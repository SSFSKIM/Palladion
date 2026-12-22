#!/usr/bin/env bash
# N5's composite on a GPU, from the checkout root inside tools/env:
#   cpp/render/coverage2d/check.sh ARTIFACTS check|times [CAPTURE...]
# check: every pixel, id and work count, validated, on each executor of the
# host. times: the node's GPU time beside today's node's (a booked window).
set -euo pipefail
out=${1:?artifacts} mode=${2:?check|times}
shift 2
export PLD_N5_VIDEOS PLD_N5_PDL
PLD_N5_VIDEOS=$(mktemp -d)
trap 'rm -rf "$PLD_N5_VIDEOS"' EXIT
python3 cpp/render/coverage2d/tests/packages.py "$PLD_N5_VIDEOS"
bin=$PWD/build/release/bin
if [[ $mode == check ]]; then
  PLD_N5_PDL=$(IFS=:; echo "$*")
  # One battery at a time on a host: wait for another checkout's.
  for ((i = 0; i < 120; ++i)); do
    rc=0
    cpp/gpu/testkit/run_battery.sh "$bin/pld-n5-compose" "$out/n5-compose" 2>&1 | tee "$out/n5-compose.log" || rc=${PIPESTATUS[0]}
    [[ $rc == 3 ]] && grep -q 'refusing to start behind' "$out/n5-compose.log" || exit "$rc"
    sleep 30
  done
  exit 3
fi
[[ $mode == times ]] || { echo "check.sh: unknown mode $mode" >&2; exit 2; }
hold=() executor=metal
[[ $(uname -s) == Darwin ]] || { hold=(--hold-clocks); executor=vulkan; }
PALLADION_GPU_EXECUTOR=$executor PALLADION_GPU_NO_VALIDATION=1 \
  tools/measure --quiet-gpu ${hold[@]+"${hold[@]}"} "$bin/pld-n5-compose-times" 21 "$PLD_N5_VIDEOS" "$@" | tee "$out/n5-compose-times.jsonl"
