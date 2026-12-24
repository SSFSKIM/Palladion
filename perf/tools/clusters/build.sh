set -e; cd ~/c1/pq-h; P=~/.local/share/palladion-deps/linux-x86_64/pkgs; V=$(ls -d $P/vulkan-sdk-*|head -1); S=$(ls -d $P/slang-2026*|head -1)
$S/bin/slangc clusters.slang -target spirv -profile spirv_1_6 -fvk-use-scalar-layout -fvk-use-entrypoint-name -O2 -o clusters.spv 
g++ -std=c++20 -O2 -I $V/include clusters.cpp -o clusters -ldl
