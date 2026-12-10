"""K6.g's capture: a package's frames rendered with entity ids by the native `palladion`, cropped
to a rectangle and kept as one compressed array file, so a host's frames travel as a few MB.

    python3 perf/tools/cardtie/capture.py PACKAGE --frames A-B --crop X0,Y0,X1,Y1 --out FILE.npz
        [--preset preview] [--size 640x360]

Runs a daemon of its own (a private PALLADION_RUNTIME_DIR beside the output, no frame cache, no
reuse: every frame is rendered) and stops it by its pid when done. The file holds `frames`
(the frame numbers), `rgba` (n, h, w, 4 uint8), `entity` (n, h, w uint32), `crop`, and the
render's report line. Raw frames are written to a scratch directory beside the output and removed.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
BIN = ROOT / "build" / "release" / "bin" / "palladion"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("package")
    ap.add_argument("--frames", required=True)
    ap.add_argument("--crop", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--preset", default="preview")
    ap.add_argument("--size", default="640x360")
    a = ap.parse_args()
    x0, y0, x1, y1 = (int(v) for v in a.crop.split(","))
    w, h = (int(v) for v in a.size.split("x"))
    out = Path(a.out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="cardtie-", dir=out.parent))
    env = dict(os.environ)
    rt = Path(tempfile.mkdtemp(prefix="cardtie-rt-", dir="/tmp"))  # short: the daemon's socket path has a length limit
    env["PALLADION_RUNTIME_DIR"] = str(rt)
    try:
        q = subprocess.run([str(BIN), "render", str(Path(a.package).resolve()), "--preset", a.preset, "--size", a.size,
                            "--frames", a.frames, "--entity", "--no-cache", "--no-reuse", "--out", str(scratch / "r")],
                           cwd="/", env=env, capture_output=True, text=True)
        st = subprocess.run([str(BIN), "daemon", "status"], cwd="/", env=env, capture_output=True, text=True)
        m = re.search(r"^running: palladiond pid (\d+)", st.stdout, re.M)
        if m:
            subprocess.run([str(BIN), "daemon", "stop"], cwd="/", env=env, capture_output=True, text=True)
        if q.returncode != 0:
            print(q.stderr[-3000:], file=sys.stderr)
            return q.returncode
        frames, rgba, ent = [], [], []
        for f in sorted((scratch / "r" / "frames").glob("*.rgba")):
            n = int(f.stem)
            c = np.fromfile(f, dtype=np.uint8).reshape(h, w, 4)
            e = np.fromfile(f.with_suffix(".entity"), dtype="<u4").reshape(h, w)
            frames.append(n)
            rgba.append(c[y0:y1, x0:x1])
            ent.append(e[y0:y1, x0:x1])
        np.savez_compressed(out, frames=np.array(frames), rgba=np.stack(rgba), entity=np.stack(ent),
                            crop=np.array([x0, y0, x1, y1]), report=np.array(q.stdout.strip()))
        print(f"{len(frames)} frames -> {out}: {q.stdout.strip()}")
        return 0
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(rt, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
