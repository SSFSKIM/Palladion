"""Fakes of the two ports (builder, frame source) over PNG fixtures; bound to C1 in M4."""

from __future__ import annotations

import copy
import hashlib
import io
import json
from pathlib import Path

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

    def frame_row(self, descriptor, size) -> dict:
        """As ``palladion keys`` prints it: ``index`` and ``within`` come from the descriptor's own
        ``index`` and ``within`` when it has them (absent: an older daemon's row)."""
        row = {"render_key": self.render_key(descriptor, size)}
        for k in ("index", "within"):
            if k in descriptor:
                row[k] = descriptor[k]
        return row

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
    """A scene script run as the runner runs it (``python/palladion/runner``), without the engine.

    ``script(bound)`` returns the requests it declares and whether it reached ``palladion.run``;
    ``bound(id)`` says whether the lock directory has an entry for the id. A build that reached
    ``run`` with every speech request bound exits 0; otherwise 4, the exit hook's report (a
    ``diagnostic``) when it stopped before ``run``.
    """

    def __init__(self, script, lock_dir, project="demo", scene="riemann", generated=None, manifest_id=None):
        self.script, self.lock_dir, self.project, self.scene = script, Path(lock_dir), project, scene
        self.generated = generated  # the GeneratedClip keys a package plays (report "generated"); None: not reported
        self.manifest_id = manifest_id  # the report's requests_manifest; None: the manifest's own (they match)
        self.builds = 0

    def build(self):
        from palladion_materializer.engine import Build
        from palladion_materializer.formats.manifest import sha256_id

        self.builds += 1
        bound = lambda rid: (self.lock_dir / "assets" / f"{rid}.json").is_file()  # noqa: E731
        requests, reached = self.script(bound)
        unbound = [r["id"] for r in requests if r["kind"] == "speech" and not bound(r["id"])]
        report = {"requests": {"ids": [r["id"] for r in requests]}}
        if unbound:
            report["unbound"] = unbound
        if not reached:
            report["diagnostic"] = {"code": "UNMATERIALIZED_SPEECH_DURATION"}
        status = 0 if reached and not unbound else 4
        doc = {"format": "palladion.requests/1", "project": self.project, "scene": self.scene,
               "requests": copy.deepcopy(requests)}
        own = sha256_id(json.dumps(doc, sort_keys=True).encode())  # the bytes the runner would have written
        report["requests_manifest"] = self.manifest_id or own
        if status == 0 and self.generated is not None:  # the runner reports it only for a package it built
            report["generated"] = list(self.generated)
        package = Path(f"pkg{self.builds}") if status == 0 else None  # a name per build: what a frame source reads
        return Build(status, doc, report, package, manifest_id=own)
