#!/bin/bash
# solids.sh SCENE FRAME [COUNT] [WIDTH HEIGHT]: what the raster of each frame draws (solids.h has the format) into
# $EDGES/solids/SCENE.FRAME, and the engine's own picture of it, RGBA, into SCENE.FRAME.raw (of a run of frames one after
# another in the first one's). On llvmpipe alone, where an address is a pointer. From the checkout, inside tools/env, after
#   cmake --build --preset release --target pld-frame-stages pld-edges
# and with the packages in $EDGES/pkg/SCENE/scene.pldn (python3 SCRIPT --build --out $EDGES/pkg/SCENE; the scripts are
# examples/classroom, examples/disc_method and perf/c11/unseen/1/{container_port,kirchhoff,saddle,forces}).
E=${EDGES:-$HOME/3d-edges}; mkdir -p "$E/solids"
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe
PLD_DUMP=$E/solids/$1.$2.raw PLD_SOLIDS=$E/solids/$1 build/release/bin/pld-frame-stages solids "$E/pkg/$1/scene.pldn" "$2" "${3:-1}" "${4:-1920}" "${5:-1080}" 1 2>&1 | grep -v ^UNSEEN
