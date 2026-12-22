#!/usr/bin/env bash
# The timed sitting of edit_stages.py on one GPU machine (private probe). Run inside tools/env.
#   perf/c11/edit_stages.sh OUT        build must exist; about 12 minutes. Rows are kept as they come.
set -uo pipefail
out="$1"; mkdir -p "$out"; probe=perf/c11/edit_stages.py
uptime | tee "$out/uptime.txt"
# The GPU half of the probe is first exercised here: stop at once if it does not work.
python3 $probe --out "$out/check" --runs 1 --scenes live_tangent --edits colour > "$out/check.txt" 2>&1 || { cat "$out/check.txt"; exit 1; }
if [ "${2:-}" = picture ]; then  # one frame alone, both PNG writers, by turns: about 2 minutes
  run() { d="$1"; shift; echo "== $d"; python3 $probe --out "$out/$d" "$@" 2>&1 | tail -45; uptime | tee -a "$out/uptime.txt"; }
  for k in 1 2; do run new$k --runs 4 --edits colour; PALLADION_OLD_PNG=1 run old$k --runs 4 --edits colour; done
  exit 0
fi
python3 - "$out" <<'P'
import json, os, statistics, subprocess, sys, time
floors = {"tools/env": ["tools/env", "true"], "python -I -S": [sys.executable, "-I", "-S", "-c", "pass"],
          "python": [sys.executable, "-c", "pass"], "numpy": [sys.executable, "-c", "import numpy"],
          "palladion": [sys.executable, "-c", "import palladion"],
          "palladion+runner": [sys.executable, "-c", "import palladion, palladion.runner"]}
got = {k: [] for k in floors}
for _ in range(11):
    for k, c in floors.items():
        t = time.perf_counter(); subprocess.run(c, check=True, capture_output=True); got[k].append((time.perf_counter()-t)*1e3)
json.dump(got, open(sys.argv[1] + "/floors.json", "w"))
for k, v in got.items(): print(f"{k:18s} median {statistics.median(v[1:]):7.1f} ms   min {min(v):7.1f}")
P
run() { d="$1"; shift; echo "== $d"; python3 $probe --out "$out/$d" "$@" 2>&1 | tail -45; uptime | tee -a "$out/uptime.txt"; }
run warm --runs 7
PALLADION_OLD_PNG=1 run oldpng --runs 5 --edits colour
run cold --cold 3
run small --runs 5 --edits colour "--flags=--size 960x540"
OPENBLAS_NUM_THREADS=1 run blas1 --runs 5 --edits colour
run nocache --runs 3 --edits colour --flags=--no-cache
# The private prototypes: a ready process, with the native writer alone and with native expression nodes too. Every wire is
# compared with a fresh run's.
if spikes/edit-preview/fbwriter/build.sh; then
  for arm in "--python-writer" "" "--expr"; do
    echo "== ready $arm"; w=$(mktemp -d /tmp/pldready-XXXX)
    python3 spikes/edit-preview/ready.py "$w" $arm 2>&1 | tee -a "$out/ready.txt"; rm -r "$w"
  done
fi
uptime | tee -a "$out/uptime.txt"
