"""The recipe ``near``: the head with the shoulders out of a picture of a whole person, large. A drawer that is to draw somebody from
near follows such a cut; of the whole figure it would follow the distance as well."""

from __future__ import annotations

from importlib.metadata import version

import numpy as np
from PIL import Image

from .. import Job, NotMade
from . import detect
from .plain import OVAL

SIZE = 1024


def make(job: Job) -> dict:
    with Image.open(job.input("picture")) as im:
        im = im.convert("RGB")
    marks = detect.face(np.asarray(im))
    if marks is None:
        raise NotMade("no face is seen in this picture, so nothing could speak, look or blink: pick another take, or ask for one without a mask or helmet. "
                      "Whoever has no face is a creature that stands upright (scene.creature(..., body=\"upright\"))")
    low, high = marks[OVAL, :2].min(0), marks[OVAL, :2].max(0)
    side = float(job.parameters.get("wide", "2.15")) * max(high[1] - low[1], 1.15 * (high[0] - low[0]))
    x, y = (low[0] + high[0]) / 2, low[1] * .42 + high[1] * .58
    a, b, c, d = (round(v) for v in (x - side / 2, y - side / 2, x + side / 2, y + side / 2)) if 0 < side < float("inf") else (0,) * 4
    if c <= a or d <= b:
        raise NotMade(f"wide is {job.parameters.get('wide', '2.15')}, and so many faces high the cut would be: that leaves nothing of this picture")
    # What lies past the picture's edge is of its ground; it is laid down at the size of the cut, however wide that is asked.
    page = Image.new("RGB", (SIZE, SIZE), im.getpixel((min(4, im.width - 1), min(4, im.height - 1))))
    its = max(a, 0), max(b, 0), min(c, im.width), min(d, im.height)
    to = [round((v - o) * SIZE / size) for v, o, size in zip(its, (a, b, a, b), (c - a, d - b) * 2)]
    if to[2] > to[0] and to[3] > to[1]:
        page.paste(im.crop(its).resize((to[2] - to[0], to[3] - to[1]), Image.LANCZOS), to[:2])
    page.save(job.out / "head.png")
    return {"main": "head.png", "files": [{"path": "head.png", "role": "picture", "media_type": "image/png"}],
            "tools": {"face": "sha256:" + detect.FILES["face"].sha256, "ai-edge-litert": version("ai-edge-litert"), "pillow": version("pillow")}}
