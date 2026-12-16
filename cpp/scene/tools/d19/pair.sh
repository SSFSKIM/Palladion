#!/bin/bash
# pair.sh <base checkout under ~/c1> <package dir>... (C12 N1): untimed, launched detached with nice 10 through tools/on
# in the checkout of the head under test (palladion-eng1). The release build of every target; the eval and scene
# tests (`ctest -R "^pld_(eval|scene)" -LE gpu`) with the self-check off, then on (pld_scene_corpus_test and
# pld_scene_sparse_test set it on in their own ENVIRONMENT); the supported examples circle_area and foundation_seams
# built at this head (their narration from this host's blob store); the base checkout's pld-scene; then for every
# package of the directories and those examples, `pld-scene keys` (per frame the description's sections_digest and
# production's frame_key) at 1 and 8 steps from both binaries, compared byte for byte, each package that differs named
# with its count of frames that differ. Output under .pair; done-marker .pair/done ("build tests examples keys", 0
# each when clean; the script exits non-zero otherwise).
set -u
cd "$(dirname "$0")/../../../.." || exit 1
O=$PWD/.pair; mkdir -p "$O/keys" "$O/pk"; rm -f "$O/done"
# This invocation's own runtime directory: the daemon an example's build starts is its alone, stopped at exit, so no
# process is left working in the checkout to refuse the next sync.
mkdir -p .pair && PALLADION_RUNTIME_DIR=$(mktemp -d "$PWD/.pair/runtime.XXXXXX") || exit 1
export PALLADION_RUNTIME_DIR
stop_daemon() {
  if [ -n "$(ls -A "$PALLADION_RUNTIME_DIR" 2>/dev/null)" ]; then
    { [ -x build/release/bin/palladion ] && build/release/bin/palladion daemon stop > /dev/null 2>&1; } ||
      { echo "palladion daemon stop failed in $PALLADION_RUNTIME_DIR (kept)"; return 0; }
  fi
  rm -rf "$PALLADION_RUNTIME_DIR"
}
trap stop_daemon EXIT
B=$HOME/c1/$1; shift; L=(); [ -n "${PALLADION_BUILD_LOAD:-}" ] && L=(-- -l "$PALLADION_BUILD_LOAD")
H=$(cat .pld-sync-commit 2>/dev/null); BH=$(cat "$B/.pld-sync-commit" 2>/dev/null)
echo "pair start $(date -u +%T): this checkout at $H, base at $BH, load $(cut -d' ' -f1 /proc/loadavg)"
for c in "$H" "$BH"; do [[ $c =~ ^[0-9a-f]{40}$ ]] || { echo "CHECK FAILED: a checkout synced at '$c', not a commit"; echo "- - - 2" > "$O/done"; exit 2; }; done
[ "$H" != "$BH" ] || { echo "CHECK FAILED: both checkouts at $H"; echo "- - - 2" > "$O/done"; exit 2; }
{ cmake --preset release > "$O/configure.log" 2>&1 && cmake --build --preset release "${L[@]}" > "$O/build.log" 2>&1; }; b=$?
echo "build rc $b $(date -u +%T): $(tail -1 "$O/build.log")"; ls -l --time-style=+%FT%TZ build/release/bin/pld-scene
[ $b = 0 ] || { echo "$b - - -" > "$O/done"; exit 2; }
t=0
for sc in 0 1; do
  (cd build/release && PALLADION_SELF_CHECK=$sc ctest -R "^pld_(eval|scene)" -LE gpu -j 8 --output-on-failure > "$O/ctest-$sc.log" 2>&1); r=$?
  echo "self-check $sc rc $r $(date -u +%T): $(grep -E 'tests passed|tests failed' "$O/ctest-$sc.log")"; grep -A12 "following tests FAILED" "$O/ctest-$sc.log"
  t=$((t + r))
done
x=0
for d in circle_area foundation_seams; do
  rm -rf "$O/ex-$d"
  if python3 examples/$d/scene.py --build --size 640x360 --out "$O/ex-$d" > "$O/ex-$d.log" 2>&1 && cp "$O/ex-$d/scene.pldn" "$O/pk/$d.pldn"; then
    echo "example $d built"; else x=1; echo "example $d failed: $(tail -1 "$O/ex-$d.log")"; fi
done
{ (cd "$B" && cmake --preset release > "$O/base-configure.log" 2>&1 && cmake --build --preset release --target pld-scene "${L[@]}" > "$O/base-build.log" 2>&1); } ||
  { echo "base build failed"; echo "$b $t $x 2" > "$O/done"; exit 2; }
echo "base pld-scene built $(date -u -r "$B/build/release/bin/pld-scene" +%FT%TZ)"
k=0; frames=0; n=0; moved=0
# Every package directory named must give packages; a package is named by its directory's place and its file name.
P=(); i=0
for d in "$@" "$O/pk"; do
  i=$((i + 1)); c=0
  for f in "$d"/*.pldn; do [ -f "$f" ] && { P+=("$i:$f"); c=$((c + 1)); }; done
  echo "packages from $d: $c"
  [ $c -gt 0 ] || { echo "CHECK FAILED: no package in $d"; k=1; }
done
for e in "${P[@]}"; do
  p=${e#*:}
  for s in 1 8; do
    y=d${e%%:*}-$(basename "$p" .pldn)-s$s; n=$((n + 1))
    build/release/bin/pld-scene keys "$p" --steps $s > "$O/keys/$y-head.txt" 2> "$O/keys/$y-head.err"; r1=$?
    "$B/build/release/bin/pld-scene" keys "$p" --steps $s > "$O/keys/$y-base.txt" 2> "$O/keys/$y-base.err"; r2=$?
    c=$(wc -l < "$O/keys/$y-head.txt")
    if [ $r1 != 0 ] || [ $r2 != 0 ] || [ "$c" = 0 ]; then k=1; echo "FAILED $y: rc $r1/$r2, $c frames"; continue; fi
    if cmp -s "$O/keys/$y-head.txt" "$O/keys/$y-base.txt"; then
      frames=$((frames + c)); echo "same $y: $c frames"
    else
      moved=$((moved + 1)); echo "MOVED $y: $(diff <(cut -d' ' -f1,2 "$O/keys/$y-head.txt") <(cut -d' ' -f1,2 "$O/keys/$y-base.txt") | grep -c '^<') of $c frames' digests, $(diff <(cut -d' ' -f1,3 "$O/keys/$y-head.txt") <(cut -d' ' -f1,3 "$O/keys/$y-base.txt") | grep -c '^<') keys"
    fi
  done
done
echo "keys: $n runs, $frames frames identical in the runs that match, $moved runs moved$( [ $k = 0 ] || echo ', SOME FAILED') $(date -u +%T)"
echo "$b $t $x $k" > "$O/done" || exit 1
[ $((t + x + k)) = 0 ]
