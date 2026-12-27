"""Raw frames of ours.py, or the pictures of cycles.py, as near.jpg, whole.jpg and round.jpg (six sides on one sheet).   python3 sheet.py fr/<name> [1600x900]"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

for f in map(Path, sys.argv[1:]):
    raw = sorted((f / "frames").glob("*.rgba"))
    if raw:
        n = raw[0].stat().st_size // 4
        w = round((n * 16 / 9) ** .5)
        ims = [Image.fromarray(np.fromfile(r, np.uint8).reshape(n // w, w, 4)[..., :3]) for r in raw]
    else:
        ims = [Image.open(p).convert("RGB") for p in sorted(f.glob("[0-9]*.png"))]
    ims[0].save(f / "near.jpg", quality=92)
    for r in (*raw, *(f.glob("*.pldn") if raw else f.glob("[0-9]*.png"))):  # a package is 100 to 300 MB
        r.unlink()
    print(f, len(ims))
    if len(ims) == 1:  # the close view alone, anew
        continue
    ims[1].save(f / "whole.jpg", quality=92)
    if len(ims) == 2:  # not turned: the mark that both are there
        ims[1].resize((320, 180)).save(f / "round.jpg")
        continue
    w, h = ims[0].size
    cut = [im.crop((w // 8, 0, w - w // 8, h)).resize((w // 2, round(h * 2 / 3)), Image.LANCZOS) for im in ims[2:8]]
    page = Image.new("RGB", (min(3, len(cut)) * cut[0].width, -(-len(cut) // 3) * cut[0].height))
    for k, c in enumerate(cut):
        page.paste(c, (k % 3 * c.width, k // 3 * c.height))
    page.save(f / "round.jpg", quality=90)
