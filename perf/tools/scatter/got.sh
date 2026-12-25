#!/bin/bash
# got.sh PATTERN: brings pictures from the L4 to this machine
D=~/.local/share/palladion-3d-scatter; mkdir -p $D/try; for p in "$@"; do rsync -a "${H:-palladion-l4-spot}:3d-scatter/out/$p" $D/try/ 2>&1 | grep -v mux; done
