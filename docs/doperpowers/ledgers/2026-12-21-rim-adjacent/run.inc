# Included from the guarded one-CPU driver. The archive is c63568470.
one tar -xf - -C "$tmp"
s="$tmp/docs/doperpowers/ledgers/2026-12-20-sphere-transfer"
r="$tmp/docs/doperpowers/ledgers/2026-12-20-rim-census"
t="$tmp/docs/doperpowers/ledgers/2026-12-20-rim-transfer"
b="$tmp/docs/doperpowers/ledgers/2026-12-20-rim-residual"
w="$tmp/perf/tools/w3d/src/w3d.cpp"
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$tmp/geometry.inc"
sed -n '239,294p' "$w" > "$tmp/draws.inc"
sed -n '1,126p' "$s/study.cpp" > "$tmp/sphere_base.inc"
sed -n '1,20p' "$r/study.cpp" > "$tmp/rim_base.inc"
sed -n '17,18s|#include "|#include "../2026-12-20-rim-transfer/|;1,146p' "$t/study.cpp" > "$tmp/transfer_base.inc"
# Adapt the frozen ray consumer to the borrowed list;
# original vector paths remain available to all comparison controls.
{
    echo 'namespace transfer::lighting {'
    sed -n '/^struct Rays {/,/^};/{
        s/struct Rays {/struct TileRays {/
        s/vector<Face>/residual::FaceList/g
        p
    }' "$t/light.h"
    echo '}'
} > "$tmp/list.inc"
extra=()
if [[ ${2:-} == pack ]]; then
    [[ $# == 2 ]] || { echo "expected one frame number followed by pack" >&2; exit 2; }
    z=$(sed -n 's|^zstd_DIR:PATH=\(.*\)/lib/cmake/zstd$|\1|p' build/release/CMakeCache.txt)
    test -n "$z" && test -f "$z/include/zstd.h" && test -f "$z/lib/libzstd.a" || exit 79
    extra=(-DPLATE_ARCHIVE -I"$z/include" "$z/lib/libzstd.a")
    set -- "$1" move
fi
one clang++-20 -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
    -I"$r" -I"$s" -I"$t" -I"$tmp" -I"$b" docs/doperpowers/ledgers/2026-12-21-rim-adjacent/study.cpp "${extra[@]}" -o "$tmp/adjacent"
one "$tmp/adjacent" "$@"
guard
