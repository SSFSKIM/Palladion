#!/bin/bash
# job.sh HOST MINUTES "script args" ["script args" ...]: several of the study's scripts as one job
cd "$(dirname "$0")"; H=$1; M=$2; shift 2; ./sync.sh $H
C=""; for a in "$@"; do C="$C echo \"== $a\"; venv/bin/python code/spikes/fine-things/$a;"; done
ssh -n $H "cd ~/fine-things && export OPENBLAS_NUM_THREADS=4 LD_LIBRARY_PATH=\$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/vulkan-sdk-*/lib/VulkanLoader/lib | head -1):\$LD_LIBRARY_PATH && ~/bin/l4-run --name 'fine-things: ${WHAT:-tries}' --limit $M --cores ${CORES:-1.5} --gb ${GB:-2} ${NEW:+--gpu} -- bash -c '($C) > out/last.txt 2>&1'; cat out/last.txt" 2>&1 | grep -v -E 'E41024|E41012|E41035|comma operator|^ *\||^[0-9]+ \||---|^ *-->|^ *$|warning'
rsync -a "$H:fine-things/out/*.jpg" ~/.local/share/fine-things/out/
