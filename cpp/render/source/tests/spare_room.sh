#!/usr/bin/env bash
# pld-source-spare on the moving W-3d shot and on Classroom, at 4K with eight steps, and in `check` (validated, equal bytes
# and keys; else `time`) at one step too. The pictures are 64 frames of W-3d from 38, and Classroom's moving camera.
set -euo pipefail
mode=$1 build=$2 out=$3
export PYTHONPATH="cpp/render/source/tests${PYTHONPATH:+:$PYTHONPATH}"  # tools/env adds the package
python3 -c "import rate, sys; from pathlib import Path; rate.build_package(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), 'classroom')" "$build" "$out"
film() {  # name scene first width height steps
  "$build/bin/pld-source-spare" "$2" "$3" 64 "$4" "$5" "$6" "$mode" | tee "$out/$1-$5p-$6-$mode.txt"
}
film w3d w3d 38 3840 2160 8
film classroom "$out/classroom.pldn" 102 3840 2160 8
if [[ $mode == check ]]; then  # how many are drawn again without motion blur
  for size in "1920 1080" "3840 2160"; do
    film w3d w3d 38 $size 1
    film classroom "$out/classroom.pldn" 102 $size 1
  done
fi
