#!/bin/bash
# M3d (C12 N1): M3c's shuffle.sh (that line's .m3c/shuffle.sh), its logs under .m3d/.
# shuffle.sh <checkout under ~/c1> <head> <jobs> <seed>...: measurement-only, untimed: compiles pld-scene once with
# -ffunction-sections in <checkout>/build/shuffle (no preset or committed file touched), then relinks it once per seed
# with lld's --shuffle-sections='.text*=<seed>' into build/shuffle/seeds/s<seed>/pld-scene, each with a PROVENANCE,
# and prints where production's six hot functions sit in every link.
set -u
CO=$1; HEAD=$2; J=$3; shift 3; FLAGS="-ffunction-sections"
cd "$HOME/c1/$CO" || exit 1
mkdir -p .m3d  # logs (not tracked)
s=$(cat .pld-sync-commit); case "$s" in "$HEAD"*) ;; *) echo "CHECK FAILED: $CO synced at $s, not $HEAD"; exit 2 ;; esac
B=$PWD/build/shuffle; echo "start $(date -u +%T) $CO at $s compile flags: $FLAGS; seeds $*"
cmake --preset release -B "$B" -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" > .m3d/shuffle-configure.log 2>&1 || { echo "configure failed"; tail -5 .m3d/shuffle-configure.log; exit 3; }
cmake --build "$B" --target pld-scene -- -j"$J" -l 48 > .m3d/shuffle-ninja.log 2>&1; rc=$?; tail -1 .m3d/shuffle-ninja.log
[ $rc = 0 ] || { echo "build failed rc $rc"; exit $rc; }
grep -q -- "-ffunction-sections" "$B/compile_commands.json" || { echo "CHECK FAILED: -ffunction-sections absent"; exit 3; }
LINK=$(ninja -C "$B" -t commands bin/pld-scene | tail -1)
# The release link goes through clang++'s default linker (GNU ld; CMAKE_LINKER is not what the driver uses): the shuffled
# links add -fuse-ld=lld, so every seed of either head is linked by lld, and each is checked for lld's .comment stamp.
case "$LINK" in *"-o bin/pld-scene "*) ;; *) echo "CHECK FAILED: no '-o bin/pld-scene' in the link"; exit 3 ;; esac
HOT="_ZNK9palladion4eval12_GLOBAL__N_18Realizer3runE Realizer::run
_ZNK9palladion4eval12_GLOBAL__N_18Realizer5drawsE Realizer::draws
_ZNK9palladion4eval14SceneEvaluator8snapshotE SceneEvaluator::snapshot
_ZN9palladion4eval13narrowed_pathE narrowed_path
_ZN9palladion4eval14apply_path_opsE apply_path_ops
_ZN9palladion5curve6strokeERKNS0_4PathERKNS0_11StrokeStyleEf curve::stroke"
hot() { llvm-nm-20 --defined-only "$1" > "$1.nm"; echo "$HOT" | while read -r p n; do awk -v p="$p" -v n="$n" 'index($3,p)==1 {a=strtonum("0x"$1); printf " %s=%x(%%64:%d)", n, a, a%64; exit}' "$1.nm"; done; echo; }
echo "unshuffled bin/pld-scene:$(hot "$B/bin/pld-scene")"
for seed in "$@"; do
  d=$B/seeds/s$seed; mkdir -p "$d"
  cmd=${LINK/-o bin\/pld-scene /-o seeds\/s$seed\/pld-scene -fuse-ld=lld -Wl,--shuffle-sections=.text*=$seed }
  ( cd "$B" && eval "$cmd" ) || { echo "link s$seed failed"; exit 4; }
  readelf -p .comment "$d/pld-scene" | grep -q "Linker: .*LLD" || { echo "CHECK FAILED: s$seed is not linked by lld"; exit 4; }
  { echo "measurement-only link: not a preset, not committed"; echo "checkout $CO synced at $s"
    echo "compile flags: $FLAGS (CMAKE_CXX_FLAGS $(grep '^CMAKE_CXX_FLAGS:' $B/CMakeCache.txt | cut -d= -f2-)), Release -O3 -DNDEBUG"
    echo "link: the release link of bin/pld-scene plus -fuse-ld=lld -Wl,--shuffle-sections=.text*=$seed ($(readelf -p .comment $d/pld-scene | grep -o "Linker: [^]]*LLD [0-9.]*" | head -1))"
    echo "built $(date -u -r $d/pld-scene +%FT%TZ) sha256 $(sha256sum $d/pld-scene | cut -c1-16) size $(stat -c %s $d/pld-scene)"; } > "$d/PROVENANCE"
  echo "s$seed sha256 $(sha256sum $d/pld-scene | cut -c1-12) built $(date -u -r $d/pld-scene +%T):$(hot "$d/pld-scene")"
done
echo "shuffle done rc 0 $(date -u +%T)"
