# on-l4.sh [--now | --timed] COMMAND...: on a machine with the card. Builds what changed, then runs the commands (several, apart by " ++ ") in line for the
# card, ten minutes at most each. Sources and stages lie in ~/film-light.
cd ~/film-light; mkdir -p bin out ~/locks; [ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh
line="flock -w 28000 $HOME/locks/measure"; [ "$1" = --now ] && { line=; shift; }  # --now: beside whatever runs (tests on a card of our own)
timed=; [ "$1" = --timed ] && { timed="bash src/mark.sh --guard"; shift; }
D=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/include | head -1); export SLANGC=$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1)
export SHADERS=$HOME/film-light/src LOOK=$HOME/film-light/src/agx_film_contrast.spi1d
h=$(cat src/light.cpp src/gpu.h | md5sum | cut -c1-12); B=bin/pld-film-light.$h
[ -x $B ] || clang++-20 -std=c++23 -O2 -isystem $D src/light.cpp -o $B -L$D/../lib/VulkanLoader/lib -Wl,-rpath,$D/../lib/VulkanLoader/lib -lvulkan || exit 1
sums() { cat "$@" src/kernel.sh | md5sum | cut -c1-12; }; rest=$HOME/film-light/spv/$(sums $(ls src/*.slang | grep -v "/one.slang\|/engine_lamps.slang")); export KEPT=$HOME/film-light/spv/$(sums src/*.slang); mkdir -p $KEPT $rest
while read -r f e d; do n=$e$(echo "$d" | tr ' =' '__').spv o=$KEPT/$n; [ $f = one ] || o=$rest/$n; [ -e $o ] || echo "$o $f $e${d:+ $d}"; done < src/kernels.txt | xargs -r -P 24 -L 1 bash src/kernel.sh || exit 1
ln -sf $rest/*.spv $KEPT/
export FL=$HOME/film-light/$B
# FREEZE=DIR: nothing runs; what is built and the sources as they are now lie there, and `bash DIR/run.sh COMMAND` runs it whenever its turn comes
[ -z "$FREEZE" ] || { rm -rf $FREEZE; mkdir -p $FREEZE; cp -r src $FREEZE/src; mkdir $FREEZE/spv; cp -L $KEPT/*.spv $FREEZE/spv/; cp $B $FREEZE/program; ln -s $HOME/film-light/judge $FREEZE/judge
  echo "cd ~/film-light; export FL=$FREEZE/program KEPT=$FREEZE/spv SHADERS=$FREEZE/src LOOK=$FREEZE/src/agx_film_contrast.spi1d SRC=$FREEZE/src; [ -e ~/.local/share/palladion/nvidia/env.sh ] && . ~/.local/share/palladion/nvidia/env.sh; eval \"\$1\"" > $FREEZE/run.sh; exit 0; }
[ $# = 0 ] && exit 0
all="$*"; while [ -n "$all" ]; do one=${all%% ++ *}; [ "$one" = "$all" ] && all= || all=${all#* ++ }
  for k in 1 2 3 4 5 6 7 8; do rc=0; $line $timed timeout ${LIMIT:-600} bash -c "bash src/clocked.sh; $one; kill \$(cat out/clocked.pid)" || rc=$?; [ $rc = 75 ] || break; sleep 10; done
  mid() { awk -F', ' -v k=$1 '$3 > 50 { print $k }' out/clocked | sort -n | awk '{ a[NR] = $1 } END { print NR ? a[int((NR + 1) / 2)] : "?" }'; }
  echo "clock $(mid 1) MHz, power $(mid 2) W (the middle of what a busy card showed)"
  [ $rc = 0 ] || echo "rc $rc: $one"
done
