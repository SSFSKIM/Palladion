"""Placeholder plates (C6-D10): what a generation node shows before anything is spent.

Standard library only (the SDK calls it at build time). A plate is a PNG at the
request's aspect, generated locally and deterministically from the request, with no
provider call and no ledger row, returned with the declared duration and size so
the timeline is the same before and after materialization (root I2: actual clip
durations never feed back). When the request's ``first_frame`` has a frozen frame,
that frame is the plate.
"""

from __future__ import annotations

import hashlib
from dataclasses import dataclass
from typing import Any, Mapping

from .blobstore.local import BlobStore
from .formats import capabilities as caps
from .formats.manifest import request_hash
from .formats.speech import FLICKS_PER_SECOND, pcm_to_wav
from .pngio import pattern, png_size

PLATE_SHORT_SIDE = 360


@dataclass(frozen=True)
class Plate:
    blob: str
    width: int  # of the plate image
    height: int
    size: tuple[int, int]  # the final rendition's declared output size, whatever the tier (layout reads this)
    duration_flicks: int | None  # video: the declared duration; image: None


def declared_size(
    request: Mapping[str, Any], capabilities: Mapping[tuple[str, str], caps.ModelCapabilities] = caps.DEFAULT
) -> tuple[int, int]:
    """The size an image or video request lays out at: its final rendition's output size.

    The same under ``tier: "draft"``, bound or not, so a draft and its final lay out
    identically (ruling of the composite's session, 2026-12-09); a bound draft's own
    pixels are smaller (``media.width``, ``media.height``) and are fitted to this.
    """
    spec = request["spec"]
    model_caps = capabilities[(spec["provider"], spec["model"])]
    return caps.output_size(model_caps, spec, caps.effective_rendition(model_caps, request, "final"))


SILENT_RATE = 8000  # samples a second of a sound's stand-in: nothing is in it


def silence(request: Mapping[str, Any], store: BlobStore) -> str:
    """The blob that stands in for a sound that isn't there yet: nothing to hear, for as long as was asked for."""
    return store.put_bytes(pcm_to_wav(bytes(2 * (request["spec"]["duration_ms"] * SILENT_RATE // 1000)), SILENT_RATE))


def plate(
    request: Mapping[str, Any],
    store: BlobStore,
    capabilities: Mapping[tuple[str, str], caps.ModelCapabilities] = caps.DEFAULT,
    *,
    frozen_first_frame: str | None = None,
) -> Plate:
    spec = request["spec"]
    size = declared_size(request, capabilities)
    duration = spec["duration_s"] * FLICKS_PER_SECOND if request["kind"] == "video" else None
    if frozen_first_frame is not None and store.has(frozen_first_frame):
        with open(store.get(frozen_first_frame), "rb") as f:
            w, h = png_size(f.read(24))
        return Plate(frozen_first_frame, w, h, size, duration)
    aw, ah = spec.get("aspect", [16, 9])
    if aw >= ah:
        w, h = round(PLATE_SHORT_SIDE * aw / ah), PLATE_SHORT_SIDE
    else:
        w, h = PLATE_SHORT_SIDE, round(PLATE_SHORT_SIDE * ah / aw)
    seed = hashlib.sha256(request_hash(request).encode()).digest()
    return Plate(store.put_bytes(pattern(w, h, seed)), w, h, size, duration)
