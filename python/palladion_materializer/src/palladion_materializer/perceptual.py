"""Perceptual comparison of conditioning frames (C6-D10, root I5): tile-wise PSNR.

Computed on the 8-bit display-encoded RGB frame. Two frames are visibly unchanged
when every tile scores at least ``THRESHOLD_DB``. The thresholds are fixed by the
committed fixtures in ``fixtures/perceptual/``: identical frames and a uniform
one-code-value shift (48.13 dB) must pass; a small displaced object and a visible
regional colour change must fail. ``C9`` compares frames across hosts with the
same mechanism and should share those fixtures.
"""

from __future__ import annotations

import io
import math
from pathlib import Path

TILE = 32
THRESHOLD_DB = 40.0


def load_rgb(data: bytes | str | Path):
    """An ``H x W x 3`` uint8 array from PNG (or any Pillow-readable) bytes or a path."""
    import numpy as np
    from PIL import Image

    src = io.BytesIO(data) if isinstance(data, bytes) else data
    with Image.open(src) as im:
        return np.asarray(im.convert("RGB"), dtype=np.uint8)


def tile_psnr(a, b, tile: int = TILE):
    """Per-tile PSNR in dB (``inf`` where a tile is identical), as an array of tiles."""
    import numpy as np

    if a.shape != b.shape:
        raise ValueError(f"frames differ in size: {a.shape} and {b.shape}")
    d = (a.astype(np.int32) - b.astype(np.int32)) ** 2
    h, w = d.shape[:2]
    ty, tx = -(-h // tile), -(-w // tile)
    pad = np.zeros((ty * tile, tx * tile, d.shape[2]), dtype=np.int64)
    pad[:h, :w] = d
    counts = np.zeros((ty * tile, tx * tile), dtype=np.int64)
    counts[:h, :w] = 1
    sums = pad.reshape(ty, tile, tx, tile, -1).sum(axis=(1, 3, 4))
    n = counts.reshape(ty, tile, tx, tile).sum(axis=(1, 3)) * d.shape[2]
    mse = sums / n
    with np.errstate(divide="ignore"):
        return np.where(mse == 0, np.inf, 10 * np.log10(255.0**2 / np.where(mse == 0, 1, mse)))


def min_tile_psnr(a, b, tile: int = TILE) -> float:
    return float(tile_psnr(a, b, tile).min())


def visibly_unchanged(a, b, *, threshold_db: float = THRESHOLD_DB, tile: int = TILE) -> bool:
    if a.shape != b.shape:
        return False
    score = min_tile_psnr(a, b, tile)
    return math.isinf(score) or score >= threshold_db
