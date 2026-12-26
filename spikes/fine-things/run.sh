#!/bin/bash
# [NEW=1] run.sh HOST MINUTES script args: the study's files to a machine with a card, one short job in its line there, its pictures back
# NEW=1: some kernel in it has never run; it then stands in the line of the GPU jobs, so that a fault of the card is traced to it.
# Without: only for kernels that have run clean, under a minute, one job at a time (compute-manager, 26 December)
cd "$(dirname "$0")"; H=$1; M=$2; shift 2; ./sync.sh $H
ssh -n $H "cd ~/fine-things && export LD_LIBRARY_PATH=\$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib | head -1):\$LD_LIBRARY_PATH && ~/bin/l4-run --name 'fine-things: $1' --limit $M --cores ${CORES:-1.5} --gb ${GB:-2} ${NEW:+--gpu} -- env OPENBLAS_NUM_THREADS=4 venv/bin/python code/spikes/fine-things/$*" 2>&1 | grep -v -E 'E41024|E41012|comma operator|^ *\||^[0-9]+ \||---|^ *-->' | tail -${LINES_:-40}
rsync -a "$H:fine-things/out/*.jpg" ~/.local/share/fine-things/out/
