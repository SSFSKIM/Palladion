#!/bin/bash
# run.sh MINUTES COMMAND...: one program of the study on the shared L4, untimed
cd ~/3d-scatter; export LD_LIBRARY_PATH=$HOME/sdk/1.4.363.1/x86_64/lib/VulkanLoader/lib; exec ~/bin/l4-run --name "3d-light: light inside things, pictures" --limit $1 --cores 2 --gb 8 --gpu -- "${@:2}"
