#!/bin/bash
# l40.sh PROGRAM ARGS...: the study on the L40S pod, beside others' untimed work (only while its lease runs)
cd "$(dirname "$0")"; for i in 1 2 3; do rsync -a --exclude 'gen_*' --exclude __pycache__ *.py *.slang *.sh l40s:3d-scatter/src/ 2>/dev/null && break; sleep 2; done
V=; for v in BUILD_T TAG MOST SPOTS SPACING RELIEF PATIENCE EXACT_S; do [ -n "${!v}" ] && V="$V $v=${!v}"; done
ssh l40s "export X=1 $V; . ~/.local/share/palladion/nvidia/env.sh; mkdir -p ~/locks; cd ~/3d-scatter/src; exec flock -s ~/locks/measure ../venv/bin/python $*" 2>&1 | grep -v 'mux_client\|ControlSocket'
