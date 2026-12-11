#!/usr/bin/env bash
# The bin directory perf/tools/pdl/judge_fixtures.py judges a candidate through (notes/judge.md):
#   spikes/tier0n/common/tools/judge_bin.sh <build bin dir> <new dir>
# links pld-exact and pld-compare from the build, and pld-tier0 to tier0n-fd15-shim. Then, from the checkout root
# inside tools/env:
#   TIER0N_CANDIDATE='<command writing {out} from {pdl} {frame} {scale}>' \
#     python3 perf/tools/pdl/judge_fixtures.py --bin <new dir> --modes hybrid64 --json <out.json>
# (or TIER0N_SHIM_ORACLE=prod|fxp for the adapter's self-test).
set -euo pipefail
bin="$(cd "${1:?usage: judge_bin.sh <build bin dir> <new dir>}" && pwd)"
dir="${2:?usage: judge_bin.sh <build bin dir> <new dir>}"
for t in pld-exact pld-compare tier0n-fd15-shim; do
  [ -x "$bin/$t" ] || { echo "judge_bin.sh: $t is not built in the bin dir" >&2; exit 1; }
done
mkdir -p "$dir"
ln -sfn "$bin/pld-exact" "$dir/pld-exact"
ln -sfn "$bin/pld-compare" "$dir/pld-compare"
ln -sfn "$bin/tier0n-fd15-shim" "$dir/pld-tier0"
echo "judge bin: $dir"
