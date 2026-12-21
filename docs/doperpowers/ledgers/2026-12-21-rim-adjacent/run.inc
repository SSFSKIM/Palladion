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
# Retain both original implementations as controls. Only change the
# face list ownership of the two overloads used for the shared path.
{
    echo "namespace transfer {"
    sed -n '/^inline Sample shadePose(/,/^}$/{
        /vector<Face> faces;/d
        /c.collect(p.first,p.second,faces);/d
        s/LightBill\& bill){/LightBill\& bill,const vector<Face>\& faces){/
        p
    }' "$t/light.h"
    echo "} namespace residual {"
    sed -n '/^inline Result correct(/,/^}$/{
        /vector<Face> faces;/d
        /c.collect(p.first,p.second,faces);/d
        s/Bill\& bill){/Bill\& bill,const vector<Face>\& faces){/
        p
    }' "$b/residual.h"
    echo "}"
} > "$tmp/shared.inc"
one clang++-20 -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
    -I"$r" -I"$s" -I"$t" -I"$tmp" -I"$b" docs/doperpowers/ledgers/2026-12-21-rim-adjacent/study.cpp -o "$tmp/adjacent"
one "$tmp/adjacent"
guard
