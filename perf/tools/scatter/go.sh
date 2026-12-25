#!/bin/bash
# go.sh MINUTES PROGRAM ARGS...: copies the study to the L4 and runs one of its programs there
H=${H:-palladion-l4-spot}; cd "$(dirname "$0")"; rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang *.sh $H:3d-scatter/src/ 2>&1 | grep -v mux; m=$1; shift; ssh $H "bash ~/3d-scatter/src/run.sh $m ~/3d-scatter/venv/bin/python ~/3d-scatter/src/$*" 2>&1 | grep -v 'mux_client\|ControlSocket\|up after'
