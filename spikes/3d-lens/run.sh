# run.sh ARGS...: pld-lens on this machine, built first if its source is newer; run it inside l4-run
cd ~/c1/scratch-3d-rays-git && eval "$(tools/env --print)" && cd ~/3d-lens/src
V=$VULKAN_SDK; B=~/3d-lens/bin/pld-lens
if [ ! -e $B ] || [ -n "$(find . -name '*.cpp' -newer $B -o -name '*.h' -newer $B)" ]; then g++ -std=c++20 -O2 -I$V/include lens.cpp -o $B.new -L$V/lib/VulkanLoader/lib -lvulkan -Wl,-rpath,$V/lib/VulkanLoader/lib && mv $B.new $B || exit 1; fi
export SLANGC=slangc SHADERS=$HOME/3d-lens/src; cd ~/3d-lens; exec $B "$@"
