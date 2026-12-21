#!/usr/bin/env bash
# Stage before cmake --preset release. Input: the gate's blob directory,
# or a hand build's directory of the same files named by basename.
set -euo pipefail
source "$(dirname "$0")/cpu_inputs.sh"
python3 -I - "${1:-${PALLADION_GATE_BLOBS:?}}" "$manifest" "${sources[@]}" <<'PY'
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

src = Path(sys.argv[1])
ids = {b["name"]: b["blob"] for b in json.loads(Path(sys.argv[2]).read_text())["blobs"]}
dst = Path("build/release/n5-cpux-b083dec1b")
dst.parent.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
    stage = Path(tmp) / "sources"
    for path in map(Path, sys.argv[3:]):
        data = (src / path.name).read_bytes()
        if "sha256:" + hashlib.sha256(data).hexdigest() != ids[path.name]:
            sys.exit(f"n5-cpu: wrong input: {path.name}")
        if dst.exists():
            if (dst / path).read_bytes() != data:
                sys.exit(f"n5-cpu: staged source differs: {path}")
        else:
            (stage / path.parent).mkdir(parents=True, exist_ok=True)
            (stage / path).write_bytes(data)
    if stage.exists():
        stage.rename(dst)
    fixed = Path(tmp) / "closed.cpp"
    patch = Path("cpp/render/coverage2d/tests/cpu_closed.patch")
    subprocess.run(["patch", "-s", "-o", str(fixed), str(dst / "cpux/src/cpux.cpp"), str(patch)], check=True)
    target = dst / "cpux/src/closed.cpp"
    if not target.exists():
        fixed.rename(target)
    elif target.read_bytes() != fixed.read_bytes():
        sys.exit("n5-cpu: staged closed variant differs")
PY
