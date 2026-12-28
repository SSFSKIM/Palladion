#!/bin/bash
# still.sh NAME AT light.py's words...: the room at AT with that light, drawn by the engine, as out/NAME.png. The drawings face on in out/pAT.
name=$1 at=$2; shift 2
[ -f out/p$at/moth.w.png ] || bash examples/clockmaker/parts.sh out/p$at $at
python3 examples/clockmaker/light.py out/p$at out/lit-$name --at $at "$@" || exit 1
export PALLADION_DAEMON_IDLE_EXIT=2 PALLADION_FRAME_PATH=loop PALLADION_RUNTIME_DIR=$(mktemp -d) PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD
d=$(mktemp -d); python3 examples/clockmaker/day.py --lit out/lit-$name --at $at --shutter-angle 180 --size 1920x1080 --out $d 2>&1 | tail -4
mv $d/*.frame.png out/$name.png; rm -rf $d
