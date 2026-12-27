#!/usr/bin/env bash
# Same camera track before and after a cut between frames 11 and 12, 33 s apart.
set -eu
export PALLADION_RUNTIME_DIR="$PWD/build/cut-runtime"
export PALLADION_CACHE_DIR="$PWD/build/cache"
export PALLADION_DAEMON="$PWD/build/release/bin/palladiond"
export VK_DRIVER_FILES='' OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
mkdir -p "$PALLADION_RUNTIME_DIR" build/pk
chmod 700 "$PALLADION_RUNTIME_DIR"
trap 'build/release/bin/palladion daemon stop || :' EXIT
python3 -I - <<'PY'
from pathlib import Path
text = Path("perf/c11/unseen/1-again/hub_gear/scene.py").read_text()
before, camera = text.split("view = scene.camera")
body, after = camera.split("# ----", 1)
assert body.count("table(way(") == 4
Path("build/cut.py").write_text(before + """
def shot(values):
    t = X.where(X.time() < 11.5 / FPS, X.time(), X.time() + 33.)
    return X.sampled(X.SampledTable(0, float(T[-1]), [float(v) for v in values]), t)

view = scene.camera""" + body.replace("table(way(", "shot(way(") + "# ----" + after)
PY
python3 build/cut.py --build --out "$PALLADION_RUNTIME_DIR/hub_cut"
cp "$PALLADION_RUNTIME_DIR/hub_cut/cut.pldn" build/pk/hub_cut.pldn
