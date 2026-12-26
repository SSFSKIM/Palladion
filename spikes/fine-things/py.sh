#!/bin/bash
# py.sh HOST script args: a script that needs no card
cd "$(dirname "$0")"; H=$1; shift; ./sync.sh $H
ssh -n $H "cd ~/fine-things && export OPENBLAS_NUM_THREADS=2 LD_LIBRARY_PATH=\$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib | head -1) && timeout ${T:-110} venv/bin/python code/spikes/fine-things/$*" 2>&1 | tail -${LINES_:-60}
