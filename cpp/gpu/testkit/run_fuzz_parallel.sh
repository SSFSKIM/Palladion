#!/usr/bin/env bash
# The differential's fresh-memory mode (Differential.FreshMemory; issue #343) over a seed window in parallel: the window
# cut into disjoint ranges, one run_battery.sh each (so every executor of the host, each under its validation), all at
# once, each with its own devices. Untimed: the processes share the GPU, and nothing timed may run beside them. Run from
# the checkout root inside tools/env.
#   cpp/gpu/testkit/run_fuzz_parallel.sh <binary> <out> <first seed> <seeds> <chunk>
# PALLADION_FUZZ_PROCS: the ranges (default: the host's cores less one, at most the seeds). PALLADION_FUZZ_BOUND_S: the
# whole run's bound in seconds (default 3600); past it every range still running is stopped by its own pid, and the run
# fails naming the bound. Each range's lines carry its prefix ([r03 seeds 193..256]); a range's failing graphs print at
# once ("FAIL seed S graph K") and its last line counts and lists them. The run fails if any range does.
#
# run_battery.sh refuses to start behind an earlier battery process of the same user (an Apple GPU can hold a process
# the watchdog aborted for minutes). The same refusal is made here once, for the whole run, and this script's pid holds
# that lock while the ranges run; each range's run_battery.sh keeps its own lock in a directory of its own.
set -euo pipefail
bin="${1:?usage: run_fuzz_parallel.sh <binary> <out> <first seed> <seeds> <chunk>}"
out="${2:?usage}"
first="${3:?usage}"
seeds="${4:?usage}"
chunk="${5:?usage}"
for v in "$first" "$seeds" "$chunk"; do
  [[ "$v" =~ ^[0-9]+$ ]] && [ "$v" -gt 0 ] || { echo "run_fuzz_parallel.sh: '$v' is not a count of at least 1" >&2; exit 2; }
done
[ -x "$bin" ] || { echo "run_fuzz_parallel.sh: no test binary at $bin (build it first)" >&2; exit 2; }
here="$(cd "$(dirname "$0")" && pwd)"
cores="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
procs="${PALLADION_FUZZ_PROCS:-$((cores > 1 ? cores - 1 : 1))}"
[[ "$procs" =~ ^[0-9]+$ ]] && [ "$procs" -gt 0 ] || { echo "run_fuzz_parallel.sh: PALLADION_FUZZ_PROCS='$procs'" >&2; exit 2; }
[ "$procs" -le "$seeds" ] || procs="$seeds"
bound="${PALLADION_FUZZ_BOUND_S:-3600}"
mkdir -p "$out"

lock="${TMPDIR:-/tmp}/palladion-gpu-battery-$(id -u).pid"
if [ -f "$lock" ]; then
  old="$(cat "$lock" 2>/dev/null || true)"
  if [ -n "$old" ] && kill -0 "$old" 2>/dev/null; then
    echo "run_fuzz_parallel.sh: an earlier battery process (pid $old) has not gone; refusing to start behind it" >&2
    exit 3
  fi
fi
echo "$$" > "$lock"
work="$(mktemp -d "${TMPDIR:-/tmp}/pld-fuzz-parallel.XXXXXX")"

pids=()
names=()
stopAll() {
  for p in "${pids[@]}"; do kill "$p" 2>/dev/null || true; done
}
cleanup() {
  stopAll
  rm -f "$lock"
  rm -rf "$work"
}
trap cleanup EXIT
trap 'echo "run_fuzz_parallel.sh: stopped by a signal; stopping every range" >&2; exit 130' INT TERM

echo "[gpu-fuzz] parallel fresh-memory: seeds $first..$((first + seeds - 1)), $procs ranges, chunks of $chunk, bound ${bound}s"
start=$(date +%s)
per=$(((seeds + procs - 1) / procs))
for ((i = 0; i < procs; i++)); do
  a=$((first + i * per))
  n=$per
  [ $((a + n)) -le $((first + seeds)) ] || n=$((first + seeds - a))
  [ "$n" -gt 0 ] || break
  name="$(printf 'r%02d seeds %d..%d' "$i" "$a" "$((a + n - 1))")"
  mkdir -p "$work/$i" "$out/r$i"
  # Each range: its own lock directory for run_battery.sh, its own artifacts, its lines prefixed as they come.
  (
    export TMPDIR="$work/$i" GTEST_FILTER="Differential.FreshMemory" PALLADION_DIFFERENTIAL_FRESH=1 \
      PALLADION_DIFFERENTIAL_FIRST_SEED="$a" PALLADION_DIFFERENTIAL_SEEDS="$n" PALLADION_DIFFERENTIAL_CHUNK="$chunk"
    exec "$here/run_battery.sh" "$bin" "$out/r$i"
  ) > >(while IFS= read -r line; do printf '[%s] %s\n' "$name" "$line"; done) 2>&1 &
  pids+=("$!")
  names+=("$name")
done

# The bound: past it, every range still running is stopped by its own pid. The watchdog's sleep holds none of the job's
# output (a process still holding it keeps the gate's node open after the ranges end), and it is stopped by its pid
# when the watchdog is: the sleep is not the watchdog's own pid, so stopping the watchdog alone would orphan it.
(
  trap 'kill "$sp" 2>/dev/null; exit 0' TERM
  sleep "$bound" </dev/null >/dev/null 2>&1 &
  sp=$!
  wait "$sp" || exit 0
  echo "run_fuzz_parallel.sh: the bound of ${bound}s passed; stopping the ranges still running" >&2
  for p in "${pids[@]}"; do kill "$p" 2>/dev/null || true; done
) </dev/null >/dev/null &
watch=$!

rc=0
failed=""
for ((i = 0; i < ${#pids[@]}; i++)); do
  if ! wait "${pids[$i]}"; then
    rc=1
    failed="$failed; ${names[$i]}"
  fi
done
kill "$watch" 2>/dev/null || true
wait "$watch" 2>/dev/null || true
pids=()
wait  # the prefixing readers
if [ "$rc" = 0 ]; then verdict="every range passed"; else verdict="failed:${failed#;}"; fi
echo "[gpu-fuzz] parallel fresh-memory: $(( $(date +%s) - start ))s; $verdict"
exit "$rc"
