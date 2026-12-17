#!/bin/bash
# N1's M4 (C12): the shuffled links of pld-scene a Linux row is judged over (C12's writer, 2026-12-16: link layout
# alone moves these paths by up to 30%, so a head is a distribution over links). From the checkout root inside
# tools/env, untimed: compiles pld-scene once with -ffunction-sections in build/shuffle (no preset or committed file
# touched), then relinks it once per seed with lld's --shuffle-sections='.text*=<seed>' into
# build/shuffle/seeds/s<seed>/pld-scene, each with a PROVENANCE naming the commit, and prints where production's
# and N1's hot functions sit in every link (they must move between seeds). The m3d line's shuffle.sh, in place.
#   bash cpp/scene/tools/m4/shuffle.sh <seed>...
set -u
cd "$(dirname "$0")/../../../.." || exit 1
FLAGS="-ffunction-sections"; mkdir -p .m4
s=$(cat .pld-sync-commit 2>/dev/null || git rev-parse HEAD); B=$PWD/build/shuffle
J=${M4_JOBS:-$(( $(nproc) / 2 ))}; L=${PALLADION_BUILD_LOAD:-$(nproc)}  # M4_JOBS: a host's job cap
NM=$(command -v llvm-nm-20 || command -v llvm-nm) || { echo "CHECK FAILED: no llvm-nm"; exit 3; }
echo "shuffle start $(date -u +%T) at $s, compile flags $FLAGS; seeds $*"
{ [ -f "$B/build.ninja" ] || cmake --preset release -B "$B" -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS"; } > .m4/shuffle-configure.log 2>&1 ||
  { echo "configure failed"; tail -5 .m4/shuffle-configure.log; exit 3; }
cmake --build "$B" --target pld-scene -- -j"$J" -l "$L" > .m4/shuffle-ninja.log 2>&1; rc=$?; tail -1 .m4/shuffle-ninja.log
[ $rc = 0 ] || { echo "build failed rc $rc"; exit 2; }
grep -q -- "-ffunction-sections" "$B/compile_commands.json" || { echo "CHECK FAILED: -ffunction-sections absent"; exit 3; }
LINK=$(ninja -C "$B" -t commands bin/pld-scene | tail -1)
# The release link goes through clang++'s default linker (GNU ld): the shuffled links add -fuse-ld=lld, so every seed
# is linked by lld, and each is checked for lld's .comment stamp.
case "$LINK" in *"-o bin/pld-scene "*) ;; *) echo "CHECK FAILED: no '-o bin/pld-scene' in the link"; exit 3 ;; esac
HOT="_ZNK9palladion4eval14SceneEvaluator8snapshotE snapshot
_ZNK9palladion4eval12_GLOBAL__N_18Realizer3runE Realizer::run
_ZN9palladion5curve6strokeERKNS0_4PathERKNS0_11StrokeStyleEf curve::stroke
_ZN9palladion5scene6WorkerC1E Worker::Worker
_ZN9palladion5scene6Worker8describeE Worker::describe"
hot() { "$NM" --defined-only "$1" > "$1.nm"; echo "$HOT" | while read -r p n; do awk -v p="$p" -v n="$n" 'index($3,p)==1 {a=strtonum("0x"$1); printf " %s=%x", n, a; exit}' "$1.nm"; done; echo; }
echo "unshuffled:$(hot "$B/bin/pld-scene")"
for seed in "$@"; do
  d=$B/seeds/s$seed; mkdir -p "$d"
  cmd=${LINK/-o bin\/pld-scene /-o seeds\/s$seed\/pld-scene -fuse-ld=lld -Wl,--shuffle-sections=.text*=$seed }
  ( cd "$B" && eval "$cmd" ) || { echo "link s$seed failed"; exit 4; }
  readelf -p .comment "$d/pld-scene" | grep -q "Linker: .*LLD" || { echo "CHECK FAILED: s$seed is not linked by lld"; exit 4; }
  { echo "measurement-only link: not a preset, not committed"; echo "checkout synced at $s"
    echo "compile flags: $FLAGS (CMAKE_CXX_FLAGS $(grep '^CMAKE_CXX_FLAGS:' "$B/CMakeCache.txt" | cut -d= -f2-)), Release"
    echo "link: the release link of bin/pld-scene plus -fuse-ld=lld -Wl,--shuffle-sections=.text*=$seed"
    echo "built $(date -u -r "$d/pld-scene" +%FT%TZ) sha256 $(sha256sum "$d/pld-scene" | cut -c1-16)"; } > "$d/PROVENANCE"
  echo "s$seed sha256 $(sha256sum "$d/pld-scene" | cut -c1-12):$(hot "$d/pld-scene")"
done
# Every seed a distinct layout: the hot functions' addresses differ between any two seeds.
n=$(for seed in "$@"; do hot "$B/seeds/s$seed/pld-scene"; done | sort -u | wc -l)
[ "$n" = "$#" ] || { echo "CHECK FAILED: $# seeds give $n distinct layouts of the hot functions"; exit 5; }
echo "shuffle done rc 0 $(date -u +%T): $# distinct layouts"
