#!/usr/bin/env bash
# Rebuild the N5/P gate manifest from the spike's closing §16 CPU arm
# and its corpus. Gate checkouts have neither the spike tree nor Git.
set -euo pipefail
pin=b083dec1bf242ea9650a9da418c80fd7bca5c413
manifest=ci/blobs/n5-cpu.json
sources=(
  cpux/src/{cpux.cpp,flat.cpp,flat.h,lanes.cpp,lanes.h}
  cpux/include/tier0n/{cpux.h,cpux_api.inc}
  cpu/src/pool.cpp cpu/include/tier0n/cpu/pool.h
  g2/src/{model.h,denorm.h} common/include/tier0n/judge.h
)
# cpu_stage.sh uses the same mapping from blob names to include paths.
if [[ ${BASH_SOURCE[0]} != "$0" ]]; then return; fi

data=${1:-"$HOME/.local/share/tier0n/data"}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/n5-cpu.XXXXXXXX")
trap 'rm -f "$tmp/source"; rmdir "$tmp"' EXIT
for path in "${sources[@]}"; do
  git show "$pin:spikes/tier0n/$path" > "$tmp/source"
  tools/gate blobs add "$manifest" "${path##*/}" "$tmp/source"
done
for name in W-math W-illus-flat S-60k F-abut-color F-abut-white F-axis F-coverage F-lanes \
            W-math-{move,paint-zero} W-illus-flat-{move,paint-zero} S-60k-{move,paint}; do
  tools/gate blobs add "$manifest" "$name.pdl" "$data/$name.pdl"
done
