#!/bin/bash
# on an L4 or a build machine: the runner
cd "$(dirname "$0")"; V=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/ | head -1); [ probe -nt probe.cpp ] || g++ -std=c++20 -O2 -I$V/include probe.cpp -o probe -L$V/lib/VulkanLoader/lib -L$V/lib -lvulkan 2>&1 | grep -E 'error|undefined' | head; ls -la probe
