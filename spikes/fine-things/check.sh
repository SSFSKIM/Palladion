#!/bin/bash
# check.sh HOST file.slang entry...: does it compile? No card needed.
cd "$(dirname "$0")"; H=$1; F=$2; shift 2; ./sync.sh $H
ssh -n $H "cd ~/fine-things/code/spikes/fine-things; C=\$(ls ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/bin/slangc | head -1); for e in $*; do rm -f /tmp/ft-\$e.spv; \$C $F -target spirv -profile spirv_1_6 -entry \$e -stage compute -O1 -warnings-disable 30081,39001,41024,41012,41035,41018 -o /tmp/ft-\$e.spv 2>&1 | head -${LINES_:-6} && ls -la /tmp/ft-\$e.spv | awk '{print \$5, \$9}'; done"
