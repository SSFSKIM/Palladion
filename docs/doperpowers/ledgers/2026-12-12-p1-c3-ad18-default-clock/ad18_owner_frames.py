"""AD18 cross-check: the same four frames cut from the owner's own render of the scene (the reference set's
media/videos/scenes/1080p30/<SCENE>.mp4, made by the same release at 1920x1080, 30 fps), scaled to 480 x 270, and
compared with this run's release and perprop PNGs. Movie frame j is scene time j / 30 (the Cairo renderer writes one frame per
frame, waits included).

    <pinned venv>/bin/python -I -B ad18_owner_frames.py MP4 OUT TAG"""
import json
import sys
from pathlib import Path

import av
import manim
import numpy as np
from PIL import Image

MP4, OUT, TAG = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
d = json.load(open(OUT / f"{TAG}-release.json"))
t0, n = d["plays"][d["play"]]["t0"], d["frames"]
want = {"1-first": round(t0 * 30), "2-middle": round(t0 * 30) + n // 2, "3-last": round(t0 * 30) + n - 1,
        "4-after": round(d["plays"][d["play"] + 1]["t0"] * 30)}
got = {}
with av.open(str(MP4)) as c:
    for j, fr in enumerate(c.decode(video=0)):
        for lab, k in want.items():
            if j == k:
                got[lab] = fr.to_image().resize((480, 270), Image.LANCZOS)
        if j > max(want.values()):
            break
(OUT / "owner-render").mkdir(exist_ok=True)
print(f"manim.__version__ = {manim.__version__}; {TAG}: the owner's render {MP4.parent.name}/{MP4.name}, "
      f"movie frames {want}")
for lab, img in got.items():
    img.save(OUT / "owner-render" / f"{TAG}_owner-render_{lab}.png")
    theirs = np.asarray(img.convert("RGB"), dtype=float)
    for mode in ("release", "perprop"):
        ours = np.asarray(Image.open(OUT / f"{TAG}_{mode}_{lab}.png").convert("RGB"), dtype=float)
        diff = np.abs(ours - theirs)
        print(f"  {lab}: against this run's {mode} PNG, mean |diff| {diff.mean():.2f} of 255, pixels differing by "
              f"more than 64 in some channel: {int((diff.max(axis=2) > 64).sum())} of {480 * 270}")
