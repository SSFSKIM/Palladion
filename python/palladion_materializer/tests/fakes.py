"""Fakes of the two ports (builder, frame source) over PNG fixtures; bound to C1 in M4."""

from __future__ import annotations

import copy
import hashlib
import io
import json

import numpy as np
from PIL import Image, ImageDraw


class FakeFrameSource:
    """Descriptors are ``{"scene": name, "object_x": int, "texture": str, "epoch": int}``.

    The render key covers the whole descriptor and the size (as a real render key covers
    every value that reaches the frame, plus the render epoch); the pixels depend on
    everything but the epoch, so an epoch change gives a new key and identical pixels.
    """

    def __init__(self):
        self.renders = 0

    def render_key(self, descriptor, size) -> str:
        return "rk-" + hashlib.sha256(json.dumps([descriptor, list(size)], sort_keys=True).encode()).hexdigest()[:24]

    def render_png(self, descriptor, size) -> bytes:
        self.renders += 1
        w, h = size
        seed = hashlib.sha256((descriptor.get("scene", "") + descriptor.get("texture", "")).encode()).digest()
        y, x = np.mgrid[0:h, 0:w]
        img = np.stack([40 + 150 * x / w + seed[0] % 20, 60 + 120 * y / h, 120 + seed[1] % 60 + 0 * x], axis=-1)
        im = Image.fromarray(img.round().astype(np.uint8), "RGB")
        ox = descriptor.get("object_x", 0)
        s = max(4, w // 40)
        ImageDraw.Draw(im).rectangle((w // 3 + ox * w // 100, h // 2, w // 3 + ox * w // 100 + s, h // 2 + s), fill=(250, 250, 250))
        buf = io.BytesIO()
        im.save(buf, format="PNG", compress_level=1)
        return buf.getvalue()


class FakeBuilder:
    """Returns a sequence of manifests, one per build (the scene script run each time)."""

    def __init__(self, *manifests):
        self.manifests = [copy.deepcopy(m) for m in manifests]
        self.builds = 0

    def build(self):
        m = self.manifests[min(self.builds, len(self.manifests) - 1)]
        self.builds += 1
        return copy.deepcopy(m)
