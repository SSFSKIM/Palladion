"""The SHA-256 of the pinned release's PNG at each frame `registration.json` registers (C3 V10,
head 2), so the frames the registration was read from are named without being committed.

    cd <the scratch render of S14_P14Solve> && python3 frame_hashes.py <this directory>

Reads `registration.json` beside this script and `media/images/scenes/S14_P14Solve*.png` in the
working directory; writes `manim_frames.json` beside this script."""
import glob, hashlib, json, sys
from pathlib import Path

here = Path(sys.argv[1])
reg = json.loads((here / "registration.json").read_text())
pngs = sorted(glob.glob("media/images/scenes/S14_P14Solve*.png"))
out = [{"absolute": f["absolute"], "png": f["png"], "sha256": hashlib.sha256(Path(pngs[f["png"]]).read_bytes()).hexdigest()}
       for f in reg["frames"]]
(here / "manim_frames.json").write_text(json.dumps({"pngs": len(pngs), "frames": out}, indent=1) + "\n")
print(f"{len(out)} frames of {len(pngs)} PNGs")
