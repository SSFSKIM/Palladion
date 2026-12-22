#!/usr/bin/env bash
# pld-source-spare on the moving W-3d shot and on Classroom, at 4K with eight steps. `check` (validated, equal bytes and
# keys) or `time`. The pictures are 64 frames of W-3d from 38, and Classroom's moving camera.
set -euo pipefail
mode=$1 build=$2 out=$3
export PYTHONPATH="cpp/render/source/tests${PYTHONPATH:+:$PYTHONPATH}"  # tools/env adds the package
python3 -c "import rate, sys; from pathlib import Path; rate.build_package(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), 'classroom')" "$build" "$out"
"$build/bin/pld-source-spare" w3d 38 64 3840 2160 8 "$mode" | tee "$out/w3d-$mode.txt"
"$build/bin/pld-source-spare" "$out/classroom.pldn" 102 64 3840 2160 8 "$mode" | tee "$out/classroom-$mode.txt"
