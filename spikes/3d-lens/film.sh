# film.sh VERSION SUFFIX OPTIONS: my lens over C12-film-light's view VERSION, all eight frames, into out/one/VERSION+SUFFIX (960 x 540, RGB floats). FILM: where its out/one and src are
cd ~/3d-lens; v=$1 s=$2 o=$3
if [ -d ~/c1/scratch-3d-rays-git ]; then cd ~/c1/scratch-3d-rays-git && eval "$(tools/env --print)" && cd ~/3d-lens; D=$VULKAN_SDK/include CXX=g++ FILM=~/3d-lens/film WORLDS=film/worlds VIEWS=film/views PY=~/cin3d/venv/bin/python; export SLANGC=slangc; run_() { ~/bin/l4-run --name "C12-lens-3d: film frames" --limit ${LIMIT:-2} --cores 1 --gb 3 --gpu -- "$@"; }
else [ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1) CXX=clang++-20 FILM=~/film-light WORLDS=worlds VIEWS=views PY=~/3d-lens/venv/bin/python; export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1); run_() { "$@"; }; fi
export SHADERS=$HOME/3d-lens/src B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin one; [ -x $B ] || $CXX -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
mkdir -p one/$v $FILM/out/one/$v+$s; for f in ${FRAMES:-96 97 98 99 100 101 102 103}; do [ -e $VIEWS/$v ] && ln -sf ~/3d-lens/$VIEWS/$v/$f.view.*.f32 one/$v/ || ln -sf $FILM/out/one/$v/$f.view.*.f32 one/$v/; done
export v s o WORLDS; run_ bash -c 'for f in ${FRAMES:-96 97 98 99 100 101 102 103}; do WINDOW=960,540,-64,-64 $B $WORLDS/film.$f 1088 668 one/$v/$f view:1 "tiles:$s,$o" 2>&1 | grep -v "\"done\"\|\"form\""; done'
cd $FILM && $PY - $v $s ${FRAMES:-96 97 98 99 100 101 102 103} <<'P'
import sys, os; import numpy as np; sys.path.insert(0, "src"); import develop                       # the look goes over each of a pixel's two pictures; encoded after the mean
v, s = sys.argv[1:3]
for f in sys.argv[3:]:
    a, b = (np.fromfile(os.path.expanduser(f"~/3d-lens/one/{v}/{f}.{s}{k}.f32"), np.float32).reshape(668, 1088, 4)[64:604, 64:1024] for k in ("", ".b"))
    if "=" in s or a[..., 3].max() > 1.5: a[..., 3] = 1
    develop.enc(develop.film(a[..., :3]) * a[..., 3:] + develop.film(b[..., :3]) * (1 - a[..., 3:])).astype(np.float32).tofile(f"out/one/{v}+{s}/{f}.f32")
P
ls $FILM/out/one/$v+$s | wc -l
