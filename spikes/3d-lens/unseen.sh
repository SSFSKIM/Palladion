# unseen.sh NAME STAGE FRAME FOCUS FAR FORMS...: a scene of C12-film-light's stages behind a lens of mine, or one of world.py's own (STAGE -): the exact picture, my view and the forms over it, 960 x 540. On l40s.
# The view goes on for MARGIN px on every side; the forms' pictures are cut to the exact one's size.
[ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
cd ~/3d-lens; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export CHAIN=4 LOBE=32 SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1) SHADERS=$HOME/3d-lens/src
B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin out/wide; [ -x $B ] || clang++-20 -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
n=$1 s=$2 f=$3 z=$4 d=$5 m=${MARGIN:-80}; shift 5; w=$((960 + 2 * m)) h=$((540 + 2 * m)); [ -e worlds/$n ] || ~/3d-lens/venv/bin/python src/world.py $([ $s = "-" ] && echo $n worlds/$n || echo stage ~/film-light/stage/$s $f worlds/$n $z $d $LAMP) || exit 1
[ -e out/$n.e3.f32 ] || $B worlds/$n 960 540 out/$n exact:e3,${RAYS:-8192},3 exact:e1,${RAYS:-8192},1 | grep -v form
WINDOW=960,540,-$m,-$m $B worlds/$n $w $h out/wide/$n view:${VIEW:-1024} "$@" 2>&1 | grep -v '"done"\|"form"'
~/3d-lens/venv/bin/python - $n $m $w $h "$@" <<'P'
import sys, os; import numpy as np; n, m, w, h = sys.argv[1], *map(int, sys.argv[2:5])
for f in [x.split(":")[1].split(",")[0] for x in sys.argv[5:]] + ["view.near", "view.far", "view.discs"]:
    for k in ("", ".b"):
        if os.path.exists(p := f"out/wide/{n}.{f}{k}.f32"): np.fromfile(p, np.float32).reshape(h, w, 4)[m:h - m, m:w - m].tofile(f"out/{n}.{f}{k}.f32")
P
