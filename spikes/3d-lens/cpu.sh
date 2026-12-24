# cpu.sh ARGS...: pld-lens on Mesa's software driver, inside tools/env
cd "$(dirname "$0")"; V=$VULKAN_SDK; B=~/3d-lens/bin/pld-lens; mkdir -p ~/3d-lens/bin ~/3d-lens/out
if [ ! -e $B ] || [ -n "$(find . -name '*.cpp' -newer $B -o -name '*.h' -newer $B)" ]; then g++ -std=c++20 -O2 -I$V/include lens.cpp -o $B.new -L$V/lib/VulkanLoader/lib -lvulkan -Wl,-rpath,$V/lib/VulkanLoader/lib && mv $B.new $B || exit 1; fi
export SLANGC=slangc SHADERS=$PWD VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe; cd ~/3d-lens; exec nice -n 5 $B "$@"
