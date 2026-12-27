#!/bin/bash
# Builds ./dense and ./dense.spv beside this file, on a Linux host that has the engine's dependencies.
set -e; cd "$(dirname "$0")"; P=~/.local/share/palladion-deps/linux-x86_64/pkgs; V=$(ls -d $P/vulkan-sdk-*|head -1); S=$(ls -d $P/slang-2026*|head -1)
$S/bin/slangc dense.slang -target spirv -profile spirv_1_6 -fvk-use-scalar-layout -fvk-use-entrypoint-name -O2 -Wno-41024 -o dense.spv
g++ -std=c++20 -O2 -Wall -I $V/include dense.cpp -o dense -ldl
