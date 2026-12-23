#!/bin/bash
# m.sh COMMAND...: one GPU program under the machine's measuring lock
h=~/.local/share/palladion-3d-shadows; c=~/c1/3d-looks-git; [ -d $c ] || c=$h/meas; a=$(printf '%q ' "$@"); v=tools/env; [ -f $c/tools/env ] || v=
cd $c && exec $v tools/measure ${MQ:-} bash -c "cd $h; export LD_LIBRARY_PATH=\$HOME/sdk/1.4.363.1/x86_64/lib/VulkanLoader/lib; $a"
