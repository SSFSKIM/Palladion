#!/bin/bash
# go.sh MINUTES PROGRAM ARGS...: copies the study to the L4 and runs one of its programs there
H=${H:-palladion-l4-spot}; cd "$(dirname "$0")"; for f in *.py; do python3 -c "import ast,sys; ast.parse(open('$f').read())" || exit 4; done; for i in 1 2 3; do rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang *.sh $H:3d-scatter/src/ 2>/dev/null && break; sleep 3; done; m=$1; shift
V=; for v in BUILD_T TAG MOST SPOTS SPACING KEY WALKS FINE; do [ -n "${!v}" ] && V="$V $v=${!v}"; done
ssh $H "export X=1 $V; bash ~/3d-scatter/src/run.sh $m ~/3d-scatter/venv/bin/python ~/3d-scatter/src/$*" 2>&1 | grep -v 'mux_client\|ControlSocket\|up after'
