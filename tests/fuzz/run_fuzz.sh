#!/usr/bin/env bash
# The search (README.md): builds the fuzz targets in build/fuzz and runs some of them side by side.
#   tools/env tests/fuzz/run_fuzz.sh <out dir> <seconds> <processes a target> <target>...
#   tools/env tests/fuzz/run_fuzz.sh --build
#   tools/env tests/fuzz/run_fuzz.sh --reduce <out dir> <target>   keeps the inputs of its corpus that add coverage
#   tools/env tests/fuzz/run_fuzz.sh --gate <artifacts>   seeds, build and ten minutes of every target
# <out dir>/<target>/corpus carries from run to run; <out dir>/<target>/found holds each failing input.
# Exit 1 when any target found something. Linux only: Apple's toolchain has no libFuzzer.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
root=$PWD
load=${PALLADION_BUILD_LOAD:+-l $PALLADION_BUILD_LOAD}
if [ "$1" = --build ]; then
  crate=$PWD/build/fuzz-crate
  flags="-Cpasses=sancov-module"
  for a in level=4 inline-8bit-counters pc-table trace-compares; do flags+=" -Cllvm-args=-sanitizer-coverage-$a"; done
  # --target keeps the counters out of build scripts and procedural macros, which link no libFuzzer.
  RUSTC_BOOTSTRAP=1 RUSTFLAGS="$flags -Ccodegen-units=16" cargo build --quiet --locked --release --lib --target x86_64-unknown-linux-gnu \
    --manifest-path rust/palladion_typeset/Cargo.toml --target-dir "$crate" & rust=$!
  trap 'wait $rust || true' EXIT  # a failed step below leaves no build behind
  # Release, as the daemon ships, with the sanitizers and libFuzzer's counters.
  cmake --preset sanitize -B build/fuzz -DCMAKE_BUILD_TYPE=Release -DPALLADION_FUZZ=ON \
    -DCMAKE_C_FLAGS=-fsanitize=fuzzer-no-link -DCMAKE_CXX_FLAGS=-fsanitize=fuzzer-no-link \
    -DPALLADION_FUZZ_TYPESET="$crate/x86_64-unknown-linux-gnu/release/libpalladion_typeset.a" > /dev/null
  cmake --build build/fuzz --target pld_fuzz_package pld_fuzz_pldn pld_fuzz_ipc -- -j16 $load
  wait $rust; trap - EXIT
  cmake --build build/fuzz --target pld_fuzz_typeset -- $load
  exit
fi
if [ "$1" = --reduce ]; then
  export PALLADION_BLOB_ROOT=${PALLADION_BLOB_ROOT:-${PALLADION_HOME:-$HOME/.local/share/palladion}/blobs}
  export ASAN_OPTIONS=detect_leaks=0 PALLADION_SELF_CHECK=1
  c=$2/$3; mkdir "$c/reduced"
  nice -n 10 build/fuzz/tests/fuzz/pld_fuzz_"$3" -merge=1 -timeout=60 -rss_limit_mb=2048 "$c/reduced" "$c/corpus" > "$c/reduce.log" 2>&1
  rm -rf "${c:?}/corpus"; mv "$c/reduced" "$c/corpus"; find "$c/corpus" -type f | wc -l
  exit
fi
if [ "$1" = --gate ]; then
  work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
  python3 tests/fuzz/seeds/make_seeds.py --out "$work/seeds"
  nice -n 10 "$root/tests/fuzz/run_fuzz.sh" --build
  for t in package typeset; do mkdir -p "$work/$t"; mv "$work/seeds/$t" "$work/$t/corpus"; done
  mkdir -p "$work/pldn"; cp -r "$work/package/corpus" "$work/pldn/corpus"
  status=0 each=${PALLADION_FUZZ_SECONDS:-600}  # less only to try this script
  "$root/tests/fuzz/run_fuzz.sh" "$work" "$each" 8 package & a=$!
  "$root/tests/fuzz/run_fuzz.sh" "$work" "$each" 4 typeset & b=$!
  "$root/tests/fuzz/run_fuzz.sh" "$work" "$each" 1 pldn ipc & c=$!
  for p in $a $b $c; do wait $p || status=1; done
  for t in package typeset pldn ipc; do mkdir -p "$2/$t"; cp -r "$work/$t/found" "$work/$t/log/run.log" "$2/$t/"; done
  exit $status
fi
mkdir -p "$1"; out=$(cd "$1" && pwd) seconds=$2 processes=$3; shift 3
export ASAN_OPTIONS="abort_on_error=0:strict_string_checks=1:detect_stack_use_after_return=1:detect_leaks=0:handle_abort=1${ASAN_OPTIONS:+:$ASAN_OPTIONS}"
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 PALLADION_SELF_CHECK=1
export PALLADION_BLOB_ROOT=${PALLADION_BLOB_ROOT:-${PALLADION_HOME:-$HOME/.local/share/palladion}/blobs}
bin=$PWD/build/fuzz/tests/fuzz
pids=()
for t in "$@"; do
  d=$out/$t; mkdir -p "$d/corpus" "$d/found" "$d/log"
  args=(-max_total_time="$seconds" -timeout=60 -report_slow_units=60 -rss_limit_mb=4096 -malloc_limit_mb=2048 -print_final_stats=1 -artifact_prefix="$d/found/" -max_len=65536)
  [ "$t" = package ] && args+=(-max_len=1048576 -len_control=0)
  # A process runs many inputs and keeps memory between them: an oom find counts if it repeats alone.
  # Fork mode goes on past a find, so one shallow defect hides no other.
  args+=(-fork="$processes" -ignore_crashes=1 -ignore_timeouts=1 -ignore_ooms=1)
  (cd "$d/log" && nice -n 10 "$bin/pld_fuzz_$t" "${args[@]}" "$d/corpus" "$root/tests/fuzz/regressions/$t" > run.log 2>&1) & pids+=($!)
done
status=0
for p in "${pids[@]}"; do wait "$p" || { echo "a target exited $?: see its log/run.log"; status=1; }; done
for t in "$@"; do
  n=$(find "$out/$t/found" -type f | wc -l)
  echo "$t: $(grep -E '^#[0-9]+: cov' "$out/$t/log/run.log" | tail -1) found: $n"
  [ "$n" -eq 0 ] || status=1
done
exit $status
