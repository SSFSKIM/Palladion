#!/usr/bin/env bash
# From a clean private export of the sources listed in render-research.md.
set -euo pipefail
T=spikes/tier0n
S=spikes/s1
G=$T/g2/src
# Instrument a private copy: dummy translucent paints prevent cross-target
# cuts. Get BOTH single-edge analytic area and exact mask at every touch.
# Leave model's own output arithmetic alone; only the intercepted samples
# feed the experiment. One thread writes the stream.
sed -e '/#include "tier0n\/judge.h"/d' \
    -e 's/if (!complex) {/if (!complex || !::ordinary) {/' \
    -e '/if (px == dbg_x_ && py == dbg_y_)/i\
          if (touches[i] \&\& !mask) {\
            M=0; for(int s=0;s<64;++s) if(cover(winding(eds[i],Xp0+sxq[s],Yp0+syq[s]),p.rule)) M|=1ull<<s;\
          }\
          if (touches[i] || cov) ::record(en.draw,px,py,touches[i],cov,M);' \
    "$G/model.cpp" > instrument.inc
sed -n '/^uint8_t q(float x) {/,/^}/p' "$T/common/src/judge.cpp" > quantize.inc
cat > unit.cpp <<'EOF'
#include "cpp/curve/src/path.cpp"
#include "cpp/curve/src/flatten.cpp"
#include "cpp/render/tier0/src/thread_pool.cpp"
#include "cpp/render/tier0/src/pattern.cpp"
#include "groups.cpp"
EOF
clang++-20 -std=c++23 -ffp-contract=off -fno-fast-math -O2 -Wall -Wextra -Wpedantic \
  -Icpp/curve/include -Icpp/render/tier0/include -I"$G" -I"$S/common" unit.cpp -pthread -o groups
