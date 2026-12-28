#!/bin/bash
# swing.sh OUT FRAMES...: frames of the clip (swing.py)
[ -f out/p0/moth.w.png ] || bash examples/clockmaker/parts.sh out/p0 0
export PALLADION_DAEMON_IDLE_EXIT=20 PALLADION_FRAME_PATH=loop PALLADION_RUNTIME_DIR=$(mktemp -d)
[ -n "$CARD" ] || export PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD
time python3 examples/clockmaker/swing.py out/p0 "$@"
