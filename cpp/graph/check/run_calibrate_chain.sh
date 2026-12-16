#!/usr/bin/env bash
# One guarded chain attempt. The committed sweep is immutable. Only the output copy receives the
# verdict and receipt, and the lane can adopt it only if its final status is calibrated.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
. "$here/gpu_quiet.sh"
[ "$#" = 4 ] || { echo "usage: run_calibrate_chain.sh <binary> <gtest> <sweep.points.txt.gz> <out>" >&2; exit 2; }
bin=$1 filter=$2 input=$3 out=$4
for path in "$bin" "$input" "$out"; do
  [[ "$path" = /* ]] || { echo "calibration: use absolute paths" >&2; exit 2; }
done
refit="$(dirname "$bin")/graph-calibrate-refit"
[[ -x "$bin" && -x "$refit" && -f "$input" && "$input" == *.points.txt.gz ]] ||
  { echo "calibration: missing binary, status helper or compressed input" >&2; exit 2; }
if [ "${PLD_CALIBRATE_CHAIN_LOCKED-}" != 1 ]; then
  mkdir -p "$out"
  measure="$gpu_quiet_root/tools/measure"
  if [ -n "${PLD_MEASURE-}" ] && [ -n "${TMPDIR-}" ] && [[ "$PLD_MEASURE" == "${TMPDIR%/}/"* ]]; then measure="$PLD_MEASURE"; fi
  exec env PLD_CALIBRATE_CHAIN_LOCKED=1 "$measure" bash "$here/run_calibrate_chain.sh" "$@"
fi
for v in $(compgen -e); do
  case "$v" in GTEST_*|MTL_*|VK_INSTANCE_LAYERS|VK_LOADER_LAYERS_*|PALLADION_GPU_API_VALIDATION_ONLY|PALLADION_GPU_HANG_TESTS|PLD_CALIBRATE_VALIDATE) unset "$v" ;; esac
done
name=${input##*/}
art="$out/${name%.gz}"
tmp="$(mktemp "$out/.chain.XXXXXXXX")"
trap 'rm -f "$tmp"' EXIT
gzip -dc "$input" > "$tmp"
status=0
"$refit" --status "$tmp" || status=$?
[ "$status" = 6 ] || { echo "calibration: expected chain-owed sweep; nothing measured" >&2; exit 1; }
mv -f "$tmp" "$art"
if [ "$(uname -s)" = Darwin ]; then executor=metal; else executor=vulkan; fi
gpu_quiet_settle
rc=0
env PALLADION_GPU_EXECUTOR="$executor" PALLADION_REQUIRE_GPU=1 PALLADION_GPU_NO_VALIDATION=1 \
  PALLADION_GPU_ARTIFACTS="$out" PALLADION_CALIBRATION_ARTIFACT="$art" \
  "$bin" --gtest_filter="$filter" 2>&1 | gpu_quiet_path | tee "$out/calibration-chain.log" || rc=$?
if ! gpu_quiet_read after; then
  printf '\nrefused when=after rule=%s found=%s\n' "$gpu_quiet_rule" "$(gpu_quiet_pct "$gpu_quiet_found")" >> "$art" ||
    rm -f "$art"
  exit 1
fi
if [ "$rc" != 0 ] || ! grep -Fq "[       OK ] $filter " "$out/calibration-chain.log"; then
  "$refit" --guard-clear-chain --refusal-only "$art" || :
  exit 1
fi
"$refit" --guard-clear-chain "$art"
"$refit" --status "$art"
