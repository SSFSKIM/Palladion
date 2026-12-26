#!/bin/bash
# On a card's machine, from ~/3d-glow, in that machine's queue: card.sh [--fast] [--parts] scene... Needs data/card-SCENE.npz (card_data.py writes them), and a venv with numpy and slangpy 0.43.1.
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib 2>/dev/null | head -1)
export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
cd ~/3d-glow && exec venv/bin/python code/card.py data "$@"
