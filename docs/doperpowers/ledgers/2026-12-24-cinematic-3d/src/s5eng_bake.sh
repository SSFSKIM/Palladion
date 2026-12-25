#!/bin/bash
# s5eng_bake.sh: the bay from under the water, drawn by the engine on palladion-eng4 without a card, as four pictures for the water (s5/bake-*.npy)
cd "$(dirname "$0")"; H=palladion-eng4; rsync -a shot5_engine*.py shot5_engine*.slang $H:c1/cin3d-s5-eng/
ssh -o ConnectTimeout=120 $H 'cd ~/c1/cin3d-s5-eng; d=$HOME/c1/cin3d-engine-50; eval "$($d/tools/env --print)"; export PYTHONDONTWRITEBYTECODE=1 PALLADION_DAEMON=$d/build/release/bin/palladiond PALLADION_RUNTIME_DIR=/tmp/cin3d-s5-r PALLADION_CACHE_DIR=$HOME/c1/cin3d-s5-eng/cache PALLADION_DAEMON_IDLE_EXIT=60 PATH=$d/build/release/bin:$PATH PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD; mkdir -p -m700 $PALLADION_RUNTIME_DIR
for b in land0 land1 ship0 ship1; do echo "== $b"; BAKE=$b nice -n 5 timeout 500 python3 shot5_engine.py --at 3.5 --size 1536x864 --out out/bake-$b 2>&1 | grep -v ADVICE | tail -4 | cut -c1-600; done
python3 - <<P
import numpy as np, subprocess
for b in ("land0", "land1", "ship0", "ship1"):
    r = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", f"out/bake-{b}/shot5_engine.frame.png", "-f", "rawvideo", "-pix_fmt", "rgba", "-"], capture_output=True, check=True).stdout; a = np.frombuffer(r, np.uint8).reshape(864, 1536, 4).copy(); a[..., 3] = 255; np.save(f"s5/bake-{b}.npy", a); print(b, a.shape, a.mean((0, 1)))
P'
mkdir -p ${TMPDIR:-/tmp}/s5e/bk; rsync -a $H:c1/cin3d-s5-eng/out/bake-land1/shot5_engine.frame.png ${TMPDIR:-/tmp}/s5e/bk/land1.png; rsync -a $H:c1/cin3d-s5-eng/out/bake-ship1/shot5_engine.frame.png ${TMPDIR:-/tmp}/s5e/bk/ship1.png
