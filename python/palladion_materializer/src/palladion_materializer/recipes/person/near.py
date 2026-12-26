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
    room = int(side)
    page = Image.new("RGB", (im.width + 2 * room, im.height + 2 * room), im.getpixel((4, 4)))
    page.paste(im, (room, room))
    page.crop([round(v + room) for v in (x - side / 2, y - side / 2, x + side / 2, y + side / 2)]).resize((SIZE, SIZE), Image.LANCZOS).save(job.out / "head.png")
    return {"main": "head.png", "files": [{"path": "head.png", "role": "picture", "media_type": "image/png"}],
            "tools": {"face": "sha256:" + detect.FILES["face"].sha256, "ai-edge-litert": version("ai-edge-litert"), "pillow": version("pillow")}}
