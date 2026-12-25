# unseen.sh NAME STAGE FRAME FOCUS FAR FORMS...: a scene of C12-film-light's stages behind a lens of mine: the exact picture, my view and the forms over it, 960 x 540. On l40s.
[ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
cd ~/3d-lens; D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export CHAIN=4 LOBE=32 SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1) SHADERS=$HOME/3d-lens/src
B=bin/pld-lens-$(cat src/*.cpp src/*.h | md5sum | cut -c1-10); mkdir -p bin out; [ -x $B ] || clang++-20 -std=c++20 -O2 -isystem $D src/lens.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
n=$1 s=$2 f=$3 z=$4 d=$5; shift 5; [ -e worlds/$n ] || ~/cin3d/venv/bin/python src/world.py stage ~/film-light/stage/$s $f worlds/$n $z $d $LAMP
[ -e out/$n.e3.f32 ] || $B worlds/$n 960 540 out/$n exact:e3,${RAYS:-8192},3 exact:e1,${RAYS:-8192},1 | grep -v form
$B worlds/$n 960 540 out/$n view:1024 "$@" 2>&1 | grep -v '"done"\|"form"'
