#!/bin/bash
# built.sh NAME [VAR=value ...]: only builds scene.py's package, on the processor: does it stand?
D=${ENGINE:-$HOME/fine-things/engine}; eval "$($D/tools/env --print)"; R=$D/build/release
cd "$(dirname "$0")"; export PYTHONPATH=$PWD:$PYTHONPATH PYTHONDONTWRITEBYTECODE=1 PATH=$R/bin:$PATH
L=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/slang-*/lib 2>/dev/null | paste -sd:); export LD_LIBRARY_PATH=$L${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
export PALLADION_RUNTIME_DIR=$HOME/fine-things/run PALLADION_DAEMON_IDLE_EXIT=20; mkdir -p -m700 $PALLADION_RUNTIME_DIR
t=$(mktemp -d /tmp/fine-built-XXXX); time env N=$1 "${@:2}" timeout 300 python3 ${SCRIPT:-scene.py} --build --out $t/out 2>&1 | tail -${LINES_:-15} | cut -c1-900; ls -la $t/out; rm -rf $t
