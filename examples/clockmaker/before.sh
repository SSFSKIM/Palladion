#!/bin/bash
# before.sh NAME AT: the room as its script paints it, as out/NAME.png
export PALLADION_DAEMON_IDLE_EXIT=2 PALLADION_FRAME_PATH=loop PALLADION_RUNTIME_DIR=$(mktemp -d) PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD
d=$(mktemp -d); python3 examples/clockmaker/scene.py --at $2 --shutter-angle 180 --size 1920x1080 --out $d 2>&1 | tail -2
mv $d/*.frame.png out/$1.png; rm -rf $d
