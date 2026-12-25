# on.sh COMMAND...: on a machine with a card, in ~/clear-solids: builds what changed, then runs the commands (apart by " ++ "), $CS being the program.
cd ~/clear-solids; mkdir -p bin out spv; [ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1)
export SHADERS=$HOME/clear-solids/src LOOK=$HOME/clear-solids/src/agx_film_contrast.spi1d
h=$(cat src/clear.cpp src/light.cpp src/gpu.h | md5sum | cut -c1-12); B=bin/pld-clear-solids.$h
[ -x $B ] || { nice clang++-20 -std=c++23 -O2 -isystem $D src/clear.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan; } || exit 1
export KEPT=$HOME/clear-solids/spv/$(cat src/*.slang src/kernel.sh | md5sum | cut -c1-12); [ -d $KEPT ] || mkdir -p $KEPT
while read -r f e d; do o=$KEPT/$e$(echo "$d" | tr ' =' '__').spv; [ -e $o ] || echo "$o $f $e${d:+ $d}"; done < src/kernels.txt | nice xargs -r -P 2 -L 1 bash src/kernel.sh 2> log/kernels || { grep -A6 '^error' log/kernels | head -40; false; } || exit 1
export CS=$HOME/clear-solids/$B; [ $# = 0 ] && exit 0
# $CARD goes before what uses the card (palladion-l4-spot has a line for it: LIMIT minutes, more than 2 behind everybody). $PY: numpy, scipy and pillow.
export CARD=; [ -d ~/film-light/judge ] && { mkdir -p ~/locks; export CARD="flock -s $HOME/locks/measure timeout 300"; }; [ -x ~/bin/l4-run ] && export CARD="$HOME/bin/l4-run ${BEHIND:+--background} --name clear-solids-${NAME:-try} --limit ${LIMIT:-2} --cores ${CORES:-1} --gb 3 --gpu ${AHEAD:+--ahead $AHEAD} --"
[ -n "$TIMED" ] && export CARD="flock -w 28000 $HOME/locks/measure"  # palladion-l4: timed rows, alone, ten minutes a turn
V=$HOME/clear-solids/venv; [ -x $V/bin/python ] || { $(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/python-3.12*/bin/python3 | head -1) -m venv $V && $V/bin/pip -q install numpy scipy pillow; }; export PY=$V/bin/python
all="$*"; while [ -n "$all" ]; do one=${all%% ++ *}; [ "$one" = "$all" ] && all= || all=${all#* ++ }; bash -c "$one" || echo "rc $?: $one"; done
