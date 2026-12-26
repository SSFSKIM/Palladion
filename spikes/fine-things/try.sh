#!/bin/bash
# try.sh HOST SCENES "ACROSS ROUNDS" ["ACROSS ROUNDS" ...]: the short form at several settings, in one job
cd "$(dirname "$0")"; H=$1; S=$2; shift 2; ./sync.sh $H
C=""; for a in "$@"; do C="$C echo \"== $a\"; ${EACH:-} venv/bin/python code/spikes/fine-things/go_light.py $S $a 540;"; done
ssh -n $H "cd ~/fine-things && export OPENBLAS_NUM_THREADS=4 LD_LIBRARY_PATH=\$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib | head -1):\$LD_LIBRARY_PATH && ~/bin/l4-run --name 'fine-things: light in cells' --limit ${LIMIT:-2} --cores ${CORES:-1.5} --gb 2 ${NEW:+--gpu} -- bash -c '$C'" 2>&1 | grep -E '^==|sum [0-9]|Error|error|rounds:' | tail -${LINES_:-60}
rsync -a "$H:fine-things/out/*.jpg" ~/.local/share/fine-things/out/
