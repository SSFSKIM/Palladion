#!/usr/bin/env bash
set -eu
export PALLADION_RUNTIME_DIR="$PWD/build/rt"
export PALLADION_CACHE_DIR="$PWD/build/cache"
export PALLADION_DAEMON="$PWD/build/release/bin/palladiond"
export VK_DRIVER_FILES='' OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
mkdir -p "$PALLADION_RUNTIME_DIR" build/pk
chmod 700 "$PALLADION_RUNTIME_DIR"
trap 'build/release/bin/palladion daemon stop || :' EXIT
for f in down_landscape hub_gear container_port after_rain lens_aperture saddle reading_room before_play; do
  d=perf/c11/unseen/2/$f; [[ -d "$d" ]] || d=perf/c11/unseen/1-again/$f
  echo "$d"
  (cd "$d"; python3 scene.py --build --out "$PALLADION_RUNTIME_DIR/$f") >build/pk/$f.log 2>&1 && cp "$PALLADION_RUNTIME_DIR/$f/scene.pldn" build/pk/$f.pldn || tail -20 build/pk/$f.log
done
ls -lh build/pk
