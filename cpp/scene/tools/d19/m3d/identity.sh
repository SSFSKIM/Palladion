#!/bin/bash
# identity.sh <base checkout under ~/c1> (C12 N1 M3d): untimed, launched detached with nice 10 through tools/on in the
# checkout of the head under test (palladion-eng1): the release build and `ctest -R pld_scene` with the self-check off
# and on; N1's package set rebuilt at this head (chain.sh's packages step: the tilings, sparse and view-group tilings,
# trails, static_paths, w_math, read_leaf and the supported examples); the base checkout's pld-scene; then every
# package's `pld-scene keys` (per frame the description's sections_digest and production's frame_key) at 1 and 8
# steps from both binaries, compared byte for byte. Output under .m3d/identity; done-marker .m3d/identity/done
# ("build suite packages keys", 0 each when clean; the script exits non-zero otherwise). The suite's self-check-off
# pass is ctest's: pld_scene_corpus_test and pld_scene_sparse_test set the self-check on in their own ENVIRONMENT.
set -u
cd "$(dirname "$0")/../../../../.." || exit 1
O=$PWD/.m3d/identity; mkdir -p "$O/keys"; rm -f "$O/done"
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-identity; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
B=$HOME/c1/$1; L=(); [ -n "${PALLADION_BUILD_LOAD:-}" ] && L=(-- -l "$PALLADION_BUILD_LOAD")
H=$(cat .pld-sync-commit 2>/dev/null); BH=$(cat "$B/.pld-sync-commit" 2>/dev/null)
echo "identity start $(date -u +%T): this checkout at $H, base $1 at $BH load $(cut -d' ' -f1 /proc/loadavg)"
# Both checkouts synced from commits (tools/on --commit), and two different ones: else the proof names no heads.
for c in "$H" "$BH"; do [[ $c =~ ^[0-9a-f]{40}$ ]] || { echo "CHECK FAILED: a checkout synced at '$c', not a commit"; echo "- - - 2" > "$O/done"; exit 2; }; done
[ "$H" != "$BH" ] || { echo "CHECK FAILED: both checkouts at $H"; echo "- - - 2" > "$O/done"; exit 2; }
T="pld-scene pld_scene_test pld_scene_corpus_test pld_scene_sparse_test pld_scene_tool_test pld_scene_math_census_test pld_scene_key_contract_test"
{ cmake --preset release > "$O/configure.log" 2>&1 && cmake --build --preset release --target $T "${L[@]}" > "$O/build.log" 2>&1; }; b=$?
echo "build rc $b $(date -u +%T)"; ls -l --time-style=+%FT%TZ build/release/bin/pld-scene
[ $b = 0 ] || { echo "$b - - -" > "$O/done"; exit 2; }
(cd build/release && PALLADION_SELF_CHECK=0 ctest -R pld_scene -j 8 --output-on-failure > "$O/ctest-off.log" 2>&1); off=$?
echo "self-check off rc $off $(date -u +%T): $(grep -E 'tests passed|tests failed' "$O/ctest-off.log")"
(cd build/release && PALLADION_SELF_CHECK=1 ctest -R pld_scene -j 8 --output-on-failure > "$O/ctest-on.log" 2>&1); on=$?
echo "self-check on rc $on $(date -u +%T): $(grep -E 'tests passed|tests failed' "$O/ctest-on.log")"
rm -rf "$O/pk"; M3C_PK=$O/pk M3C_OUT=$O/chain M3C_JOBS=16 bash cpp/scene/tools/d19/chain.sh packages > "$O/packages.log" 2>&1; pk=$?
echo "packages rc $pk $(date -u +%T): $(ls "$O"/pk/*.pldn 2>/dev/null | wc -l) packages"
{ (cd "$B" && cmake --preset release > "$O/base-configure.log" 2>&1 && cmake --build --preset release --target pld-scene "${L[@]}" > "$O/base-build.log" 2>&1); } || { echo "base build failed"; echo "$b $((off + on)) $pk 2" > "$O/done"; exit 2; }
echo "base pld-scene built $(date -u -r "$B/build/release/bin/pld-scene" +%FT%TZ)"
k=0; frames=0; n=0
for p in "$O"/pk/*.pldn; do
  for s in 1 8; do
    x=$(basename "$p" .pldn)-s$s
    build/release/bin/pld-scene keys "$p" --steps $s > "$O/keys/$x-head.txt" 2> "$O/keys/$x-head.err"; r1=$?
    "$B/build/release/bin/pld-scene" keys "$p" --steps $s > "$O/keys/$x-base.txt" 2> "$O/keys/$x-base.err"; r2=$?
    c=$(wc -l < "$O/keys/$x-head.txt"); n=$((n + 1))
    if [ $r1 = 0 ] && [ $r2 = 0 ] && [ "$c" -gt 0 ] && cmp -s "$O/keys/$x-head.txt" "$O/keys/$x-base.txt"; then
      frames=$((frames + c)); echo "same $x: $c frames, $(grep -c refused "$O/keys/$x-head.txt") with a refusal"
    else k=1; echo "DIFFER $x: rc $r1/$r2, $c frames"; fi
  done
done
echo "keys: $n runs, $frames frames identical$( [ $k = 0 ] || echo ', SOME DIFFER') $(date -u +%T)"
echo "$b $((off + on)) $pk $k" > "$O/done" || exit 1
[ $((off + on + pk + k)) = 0 ]
