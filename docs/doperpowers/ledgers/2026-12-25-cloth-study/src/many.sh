#!/bin/bash
# many.sh SECONDS 'args' 'args' ...: several at once on the build machine
cd "$(dirname "$0")"; T=$1; shift; rsync -a --exclude vk.so --exclude __pycache__ . palladion-eng3:p3/src2/; for a in "$@"; do ssh palladion-eng3 "bash ~/p3/src2/lvp.sh $T $a" 2>&1 | sed "s|^|[${a:0:22}] |" & done; wait
