#!/usr/bin/env bash
# Runs a list of nvceil configurations and appends one JSON line per run to a results file.
#   matrix.sh [--quality-only DIR] MATRIX RESULTS.jsonl [-- nvceil args common to every row]
# MATRIX: one run per line, "<label> <nvceil args...>" (no quoting; blank lines and # comments skipped). Common args
# (source, --size, --token, --loops ...) go after "--" and come before each row's own, so a row overrides them
# (nvceil takes the last value of a flag).
# Env: NVCEIL     the binary (default ~/.local/share/palladion-encodeceiling/bin/nvceil, else ./build/nvceil here)
#      REPEAT     runs per row (1); repeats go round-robin over the rows (row1 row2 ... row1 row2 ...) so drift
#                 spreads across rows; each JSON line gets "repeat":k
#      ROW_TIMEOUT seconds per run (1800; nvceil's own --timeout, 900, ends a hung encode first with a JSON line);  DRY=1 prints the commands only
# --quality-only DIR: untimed, no lock. Each row is encoded once (--warmup 0 --loops 1) with --verify, its streams
#      written to DIR/<label>[.r<k>]/ (chunk files and joined.mp4), PSNR and the order check in its JSON line; for
#      QP/CQ sweeps whose quality is measured afterwards. Figures from such runs are not timings.
# Lock: under tools/measure (PALLADION_MEASURE_LOCK_FILE set) the rows run directly, the lock held once for the whole
# list; otherwise each run is wrapped in tools/measure. A run that prints no JSON (crash, timeout) gets a line with
# "ok":false. stderr of every run goes to RESULTS.log.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
qdir=
if [ "${1:-}" = --quality-only ]; then qdir=${2:?--quality-only DIR}; shift 2; fi
[ $# -ge 2 ] || { sed -n '2,17p' "$0" >&2; exit 2; }
matrix=$1 results=$2; shift 2
common=()
if [ $# -gt 0 ]; then [ "$1" = -- ] && shift; common=("$@"); fi
bin=${NVCEIL:-$HOME/.local/share/palladion-encodeceiling/bin/nvceil}
[ -x "$bin" ] || bin=$here/build/nvceil
[ -x "$bin" ] || { echo "matrix.sh: no nvceil binary (set NVCEIL)" >&2; exit 1; }
lock=()
[ -n "${PALLADION_MEASURE_LOCK_FILE:-}" ] || [ -n "$qdir" ] || lock=("$here/../../../tools/measure")
mkdir -p "$(dirname "$results")"
log=$results.log
labels=() rows=()
while IFS= read -r line || [ -n "$line" ]; do
  line=${line%%#*}
  read -r label rest <<<"$line"
  [ -n "${label:-}" ] || continue
  labels+=("$label") rows+=("${rest:-}")
done < "$matrix"
n=${#rows[@]} reps=${REPEAT:-1} total=$(( ${#rows[@]} * ${REPEAT:-1} )) k=0 fails=0
if [ -n "$qdir" ]; then how="quality-only into $qdir, untimed, no lock"
elif [ ${#lock[@]} -gt 0 ]; then how="each run under tools/measure"
else how="the caller holds the measurement lock"; fi
echo "matrix.sh: $n rows x $reps repeats, binary $bin, $how" >&2
for ((rep = 1; rep <= reps; rep++)); do
  for ((i = 0; i < n; i++)); do
    k=$((k + 1))
    read -ra args <<<"${rows[$i]}"
    cmd=("${lock[@]}" timeout "${ROW_TIMEOUT:-1800}" "$bin" --label "${labels[$i]}" "${common[@]}" "${args[@]}")
    if [ -n "$qdir" ]; then
      d=$qdir/${labels[$i]}; [ "$reps" -gt 1 ] && d=$d.r$rep
      cmd+=(--warmup 0 --loops 1 --verify --out "$d")
    fi
    if [ -n "${DRY:-}" ]; then printf '%q ' "${cmd[@]}"; echo; continue; fi
    printf '\n=== [%d/%d] %s repeat %d: %s\n' "$k" "$total" "${labels[$i]}" "$rep" "${cmd[*]}" >> "$log"
    out=$("${cmd[@]}" 2>>"$log"); rc=$?
    json=$(printf '%s\n' "$out" | grep '^{' | tail -1)
    if [ -z "$json" ]; then
      json=$(printf '{"tool":"nvceil","label":"%s","ok":false,"error":"no JSON line (exit %d)"}' "${labels[$i]}" "$rc")
    fi
    printf '%s\n' "$json" | sed "s/^{/{\"repeat\":$rep,/" >> "$results"
    fps=$(printf '%s' "$json" | grep -o '"result":{[^}]*' | grep -o '"fps":[0-9.e+]*' | head -1 | cut -d: -f2)
    okv=$(printf '%s' "$json" | grep -o '"ok":[a-z]*' | tail -1 | cut -d: -f2)
    [ "$okv" = true ] || fails=$((fails + 1))
    echo "matrix.sh: [$k/$total] ${labels[$i]} r$rep: ok=$okv fps=${fps:-?} (exit $rc)" >&2
  done
done
echo "matrix.sh: done, $fails failed run(s); results in $results" >&2
[ "$fails" -eq 0 ]
