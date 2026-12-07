"""Write the perceptual-comparison fixtures (C6-D10) to ``fixtures/perceptual/``.

A 640x360 frame with gradients, shapes and fine lines, kept inside code values
8..247 so a one-code shift never clips; and its variants. ``cases.json`` says
which comparisons against ``base.png`` must pass (visibly unchanged) and which
must fail. ``C9`` compares frames across hosts with the same mechanism and should
share these files. Deterministic: rerunning writes the same bytes with the same
Pillow and zlib.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

W, H = 640, 360
OUT = Path(__file__).resolve().parent.parent / "fixtures" / "perceptual"


def background() -> np.ndarray:
    y, x = np.mgrid[0:H, 0:W]
    r = 40 + 160 * x / (W - 1)
    g = 60 + 120 * y / (H - 1)
    b = 150 + 60 * np.sin(x / 37.0) * np.cos(y / 23.0)
    img = Image.fromarray(np.stack([r, g, b], axis=-1).round().astype(np.uint8), "RGB")
    d = ImageDraw.Draw(img)
    d.ellipse((60, 60, 220, 220), fill=(210, 90, 60), outline=(20, 20, 30), width=3)
    d.rectangle((380, 40, 600, 150), fill=(30, 140, 200))
    d.polygon([(420, 330), (520, 190), (610, 330)], fill=(240, 220, 90))
    for i in range(12):
        d.line((250 + 8 * i, 250, 300 + 8 * i, 340), fill=(15, 15, 15), width=1)
    return np.clip(np.asarray(img, dtype=np.int16), 8, 247).astype(np.uint8)


def with_object(bg: np.ndarray, x: int, y: int) -> np.ndarray:
    img = Image.fromarray(bg.copy(), "RGB")
    ImageDraw.Draw(img).rectangle((x, y, x + 11, y + 11), fill=(245, 245, 245))
    return np.asarray(img)


def save(name: str, arr: np.ndarray, level: int = 6) -> None:
    Image.fromarray(arr, "RGB").save(OUT / name, format="PNG", compress_level=level)


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    bg = background()
    base = with_object(bg, 300, 160)
    save("base.png", base)
    save("identical.png", base, level=9)  # same pixels, different bytes (a render-epoch change)
    save("shift-1.png", (base.astype(np.int16) + 1).astype(np.uint8))  # uniform one-code shift: 48.13 dB
    save("displaced-object.png", with_object(bg, 306, 160))  # the 12x12 object moved by 6 px
    regional = base.astype(np.int16)
    regional[200:280, 40:160, 0] += 8  # a 120x80 region, red raised by 8 code values
    save("regional-colour.png", regional.astype(np.uint8))
    cases = {
        "reference": "base.png",
        "must_pass": ["identical.png", "shift-1.png"],
        "must_fail": ["displaced-object.png", "regional-colour.png"],
        "uniform_shift_db": "48.13",
    }
    (OUT / "cases.json").write_text(json.dumps(cases, indent=2, sort_keys=True) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
