# run.sh ARGS...: pld-lens on this machine, built first if its source is new; run it inside l4-run. LOG: where what it says goes
cd ~/c1/scratch-3d-rays-git && eval "$(tools/env --print)" && cd ~/3d-lens/src
V=$VULKAN_SDK; B=~/3d-lens/bin/pld-lens-$(cat *.cpp *.h | md5sum | cut -c1-10)
if [ ! -e $B ]; then rm -f ~/3d-lens/bin/*; g++ -std=c++20 -O2 -I$V/include lens.cpp -o $B.new$$ -L$V/lib/VulkanLoader/lib -lvulkan -Wl,-rpath,$V/lib/VulkanLoader/lib && mv $B.new$$ $B || exit 1; fi
export SLANGC=slangc SHADERS=$HOME/3d-lens/src; cd ~/3d-lens; exec $B "$@" > ${LOG:-/dev/stdout} 2>&1
