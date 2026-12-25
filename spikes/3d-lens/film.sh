# film.sh VERSION SUFFIX OPTIONS: my lens over C12-film-light's view VERSION, all eight frames, into out/one/VERSION+SUFFIX (960 x 540, RGB floats)
[ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
v=$1 s=$2 o=$3; cd ~/3d-lens; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1) SHADERS=$HOME/3d-lens/src
B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin one; [ -x $B ] || clang++-20 -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
mkdir -p one/$v ~/film-light/out/one/$v+$s; for f in ${FRAMES:-96 97 98 99 100 101 102 103}; do [ -e views/$v ] && ln -sf ~/3d-lens/views/$v/$f.view.*.f32 one/$v/ || ln -sf ~/film-light/out/one/$v/$f.view.*.f32 one/$v/; WINDOW=960,540,-64,-64 $B worlds/film.$f 1088 668 one/$v/$f view:1 tiles:$s,$o 2>&1 | grep -v '"done"\|"form"'; done
python3 - $v $s ${FRAMES:-96 97 98 99 100 101 102 103} <<'P'
import sys, os
v, s = sys.argv[1:3]; W = 1088
for f in sys.argv[3:]:
    b = open(os.path.expanduser(f"~/3d-lens/one/{v}/{f}.{s}.f32"), "rb").read(); o = bytearray()
    for y in range(64, 604):
        r = b[(y * W + 64) * 16:(y * W + 1024) * 16]; o += b"".join(r[k:k + 12] for k in range(0, len(r), 16))
    open(os.path.expanduser(f"~/film-light/out/one/{v}+{s}/{f}.f32"), "wb").write(o)
P
ls ~/film-light/out/one/$v+$s | wc -l
