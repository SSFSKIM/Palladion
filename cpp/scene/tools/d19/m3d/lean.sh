#!/bin/bash
# lean.sh (C12 N1 M3d, the lean visit store): untimed, launched detached with nice 10 through tools/on in the checkout
# ~/c1/c12-n1-m3d-lean: suite.sh (release build, pld_scene tests self-check off and on), the sanitize preset's pld_scene
# tests, shuffle.sh's twelve links at the synced head, then disasm.py over seed 1's link of this head, M3d's (dcae33086,
# ~/c1/c12-n1-m3d), #421's head (d385638e4, ~/c1/c12-n1-m3c-levers-c) and the base's (aba038f61, ~/c1/c12-n1-m3c-base) where present. Done-marker .m3d/lean-done ("suite sanitize links").
set -u
cd "$(dirname "$0")/../../../../.." || exit 1
mkdir -p .m3d; rm -f .m3d/lean-done
D=cpp/scene/tools/d19/m3d; H=$(cat .pld-sync-commit)
echo "lean start $(date -u +%T) at $H load $(cut -d' ' -f1 /proc/loadavg)"
bash $D/suite.sh; s=$?; echo "suite rc $s $(date -u +%T)"
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-san; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
cmake --preset sanitize > .m3d/san-configure.log 2>&1 && cmake --build --preset sanitize --target pld_scene_test pld_scene_corpus_test pld_scene_sparse_test pld_scene_tool_test pld_scene_math_census_test pld_scene_key_contract_test pld-scene -- -j16 -l 48 > .m3d/san-build.log 2>&1 && ctest --preset sanitize -R pld_scene -j 8 --output-on-failure > .m3d/san-ctest.log 2>&1; z=$?
echo "sanitize rc $z $(date -u +%T): $(grep -E 'tests passed|tests failed' .m3d/san-ctest.log 2>/dev/null)"
bash $D/shuffle.sh "$(basename "$PWD")" "$H" 16 1 2 3 4 5 6 7 8 9 10 11 12 > .m3d/shuffle.log 2>&1; h=$?; echo "links rc $h $(date -u +%T)"
A=(lean=build/shuffle/seeds/s1/pld-scene m3d="$HOME/c1/c12-n1-m3d/build/shuffle/seeds/s1/pld-scene"
   pr421="$HOME/c1/c12-n1-m3c-levers-c/build/shuffle/seeds/s1/pld-scene")
# the base before M3c (aba038f61), where its links remain
[ -x "$HOME/c1/c12-n1-m3c-base/build/shuffle/seeds/s1/pld-scene" ] && A+=(base="$HOME/c1/c12-n1-m3c-base/build/shuffle/seeds/s1/pld-scene")
for a in "${A[@]}"; do b=${a#*=}; echo "${a%%=*}: $(head -2 "$(dirname "$b")/PROVENANCE" 2>/dev/null | tail -1)"; done
python3 $D/disasm.py "${A[@]}" > .m3d/disasm.jsonl 2>&1; echo "disasm rc $?"
echo "$s $z $h" > .m3d/lean-done
