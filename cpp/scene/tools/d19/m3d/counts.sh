#!/bin/bash
# counts.sh (C12 N1 M3d), untimed, launched detached with nice 10 through tools/on: after shuffle.sh, M3d's counts and
# disassembly against #421's head. The counters of one cost run per head (seed 1's link; counts do not depend on the
# link) on W-math at 8 steps (every frame) and deep 7,143 at 8 steps (frames 0-30): steps run, records made, scene
# copies, the worker's state and its parts. Their times are under load and are not figures. Then disasm.py over both
# heads' seed-1 links. Output under .m3d/counts; done-marker .m3d/counts/done.
set -u
cd "$(dirname "$0")/../../../../.." || exit 1
C1=$HOME/c1; P32=$C1/c12-n1-m3c-levers-b/.m3c/pk32; N=$C1/${BASE:-c12-n1-m3c-levers-c}
OUT=$PWD/.m3d/counts; rm -rf "$OUT"; mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR=$PWD/.m3d/runtime-counts; mkdir -p "$PALLADION_RUNTIME_DIR"; chmod 700 "$PALLADION_RUNTIME_DIR"
export PALLADION_SELF_CHECK=0
M_BIN=$PWD/build/shuffle/seeds/s1/pld-scene; N_BIN=$N/build/shuffle/seeds/s1/pld-scene
for b in "$M_BIN" "$N_BIN"; do echo "$b built $(date -u -r "$b" +%FT%TZ) sha256 $(sha256sum "$b" | cut -c1-16)"; done
echo "M3d at $(cat .pld-sync-commit); base at $(cat $N/.pld-sync-commit)"
for h in m3d base; do b=$M_BIN; [ $h = base ] && b=$N_BIN
  "$b" cost "$P32/w_math.pldn" --steps 8 > "$OUT/$h-w_math-s8.json" 2>&1; echo "$h w_math s8 rc $?"
  "$b" cost "$P32/w_math.pldn" --steps 1 > "$OUT/$h-w_math-s1.json" 2>&1; echo "$h w_math s1 rc $?"
  "$b" cost "$P32/glyph_tiling_vzoom_deep_7143.pldn" --steps 8 --frames 0:30 > "$OUT/$h-deep_7143-s8.json" 2>&1; echo "$h deep s8 rc $?"
done
python3 "$(dirname "$0")/disasm.py" m3d="$M_BIN" base="$N_BIN" > "$OUT/disasm.jsonl" 2>&1; echo "disasm rc $?"
touch "$OUT/done"
