# film.sh VERSION SUFFIX OPTIONS: my lens over C12-film-light's view VERSION, all eight frames, into out/one/VERSION+SUFFIX (960 x 540, RGB floats)
[ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
v=$1 s=$2 o=$3; cd ~/3d-lens; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1) SHADERS=$HOME/3d-lens/src
B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin one; [ -x $B ] || clang++-20 -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
mkdir -p one/$v ~/film-light/out/one/$v+$s; for f in ${FRAMES:-96 97 98 99 100 101 102 103}; do [ -e views/$v ] && ln -sf ~/3d-lens/views/$v/$f.view.*.f32 one/$v/ || ln -sf ~/film-light/out/one/$v/$f.view.*.f32 one/$v/; WINDOW=960,540,-64,-64 $B worlds/film.$f 1088 668 one/$v/$f view:1 tiles:$s,$o 2>&1 | grep -v '"done"\|"form"'; done
cd ~/film-light && ~/3d-lens/venv/bin/python - $v $s ${FRAMES:-96 97 98 99 100 101 102 103} <<'P'
import sys, os; import numpy as np; sys.path.insert(0, "src"); import develop                       # the look goes over each of a pixel's two pictures; encoded after the mean
v, s = sys.argv[1:3]
for f in sys.argv[3:]:
    a, b = (np.fromfile(os.path.expanduser(f"~/3d-lens/one/{v}/{f}.{s}{k}.f32"), np.float32).reshape(668, 1088, 4)[64:604, 64:1024] for k in ("", ".b"))
    if "=" in s or a[..., 3].max() > 1.5: a[..., 3] = 1
    develop.enc(develop.film(a[..., :3]) * a[..., 3:] + develop.film(b[..., :3]) * (1 - a[..., 3:])).astype(np.float32).tofile(f"out/one/{v}+{s}/{f}.f32")
P
ls ~/film-light/out/one/$v+$s | wc -l
