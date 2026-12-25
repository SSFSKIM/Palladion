#!/bin/bash
# timed.sh LINES...: takes times on the machine kept for that, alone under its lock, at held clocks, ten minutes at most. Each argument is one line for times.py
H=palladion-l4; cd "$(dirname "$0")"; for f in *.py; do python3 -c "import ast; ast.parse(open('$f').read())" || exit 4; done; rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang $H:3d-scatter/src/ 2>&1 | grep -v mux
L=; for a in "$@"; do L="$L ../venv/bin/python $(echo "$a" | grep -q '\.py' && echo "$a" || echo "times.py $a");"; done
ssh $H "cd ~/3d-scatter/src; export LD_LIBRARY_PATH=\$HOME/sdk/1.4.363.1/x86_64/lib/VulkanLoader/lib OPENBLAS_NUM_THREADS=4 BUILD_T=${BUILD_T:-0} PATIENCE=30; flock ~/locks/measure timeout 590 bash ~/c1/3d-shadows-git/perf/tools/hold_clocks.sh bash -c '$L'" 2>&1 | grep -v 'mux_client\|ControlSocket\|up after'
