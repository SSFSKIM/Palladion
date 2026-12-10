"""K6.g's identity and card evidence: every frame of each package rendered by one checkout's
`palladion` (no cache, no reuse, entity ids), its colour and entity bytes hashed per frame, and for
the card packages the frames kept, cropped, as one compressed array file (motion.py, violations.py).

    python3 perf/tools/cardtie/renders.py CHECKOUT OUTDIR PACKAGE[:x0,y0,x1,y1[:first-last]] ...

Writes OUTDIR/<package stem>.hashes.json ({frame: [colour sha256, entity sha256]}) and, for a
package given a crop, OUTDIR/<stem>.npz (frames, rgba, entity, crop). A private runtime directory;
the daemon is stopped by its own `daemon stop` there; raw frames are deleted.
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

W, H = 640, 360


def main() -> int:
    checkout, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    binary = checkout / "build" / "release" / "bin" / "palladion"
    scratch = Path(tempfile.mkdtemp(prefix="renders-", dir=out))
    rt = Path(tempfile.mkdtemp(prefix="renders-rt-", dir="/tmp"))  # 0700; short: the daemon's socket path has a length limit
    # This checkout's daemon, whatever PALLADION_DAEMON the caller has: two builds must not share one.
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_DAEMON=str(checkout / "build" / "release" / "bin" / "palladiond"))
    try:
        for spec in sys.argv[3:]:
            parts = spec.split(":")
            pkg = Path(parts[0]).resolve()
            crop = [int(v) for v in parts[1].split(",")] if len(parts) > 1 else None
            span = [int(v) for v in parts[2].split("-")] if len(parts) > 2 else None
            r = scratch / "r"
            shutil.rmtree(r, ignore_errors=True)
            q = subprocess.run([str(binary), "render", str(pkg), "--preset", "preview", "--size", f"{W}x{H}", "--entity", "--no-cache",
                                "--no-reuse", "--out", str(r)], cwd="/", env=env, capture_output=True, text=True)
            if q.returncode != 0:
                print(q.stderr[-2000:], file=sys.stderr)
                return q.returncode
            hashes, frames, rgba, ent = {}, [], [], []
            for f in sorted((r / "frames").glob("*.rgba")):
                n = int(f.stem)
                c, e = f.read_bytes(), f.with_suffix(".entity").read_bytes()
                hashes[n] = [hashlib.sha256(c).hexdigest(), hashlib.sha256(e).hexdigest()]
                if crop and (span is None or span[0] <= n <= span[1]):
                    x0, y0, x1, y1 = crop
                    frames.append(n)
                    rgba.append(np.frombuffer(c, np.uint8).reshape(H, W, 4)[y0:y1, x0:x1].copy())  # a copy: not the whole frame kept
                    ent.append(np.frombuffer(e, "<u4").reshape(H, W)[y0:y1, x0:x1].copy())
            (out / f"{pkg.stem}.hashes.json").write_text(json.dumps({"report": q.stdout.strip(), "frames": hashes}))
            if crop:
                np.savez_compressed(out / f"{pkg.stem}.npz", frames=np.array(frames), rgba=np.stack(rgba), entity=np.stack(ent),
                                    crop=np.array(crop))
            print(f"{pkg.stem}: {len(hashes)} frames; {q.stdout.strip()}")
        return 0
    finally:
        subprocess.run([str(binary), "daemon", "stop"], cwd="/", env=env, capture_output=True)
        shutil.rmtree(scratch, ignore_errors=True)
        shutil.rmtree(rt, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
