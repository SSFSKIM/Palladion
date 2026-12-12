#!/bin/sh
# Runs every scene of oneframe.py, one process at a time, niced, on palladion-cpu, into records.jsonl.
# Usage (on the host, in a directory holding oneframe.py, corpus_cases.json and
# scenelist_gen/generate.py, a copy of main's): sh run.sh [KEY ...]
set -eu
ROOT=${ROOT:-$HOME/c1/c3-v10-suspension}
PY=$ROOT/env/bin/python
TEX=$ROOT/.TinyTeX/bin/x86_64-linux
OUT=${OUT:-records.jsonl}
cd "$(dirname "$0")"
keys=${*:-$(env -i HOME="$HOME" PATH="$TEX:/usr/bin:/bin" PYTHONHASHSEED=0 "$PY" -P -s -B oneframe.py --list)}
for k in $keys; do
  env -i HOME="$HOME" PATH="$TEX:/usr/bin:/bin" PYTHONHASHSEED=0 OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 nice -n 19 "$PY" -P -s -B oneframe.py "$k" "$OUT"
done
