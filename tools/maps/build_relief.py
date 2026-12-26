"""Makes the picture of mountains that a map's `relief` reads, `python/palladion/maps/data/relief.webp`, from Natural Earth.

    python3 tools/maps/build_relief.py SR_50M.tif [out.webp]

Natural Earth's shaded relief in grey, version 2 (naturalearthdata.com, public domain), 10800 by 5400, from
https://naciscdn.org/naturalearth/50m/raster/SR_50M.zip. Its flat land and sea are the grey 206. Needs Pillow."""

import hashlib
import sys
from pathlib import Path

from PIL import Image

SHA = "aff6ec6905554ed489087edf46e61cbf68c810fe99f2a1d2cddda7e986a540a2"

if __name__ == "__main__":
    raw = Path(sys.argv[1])
    got = hashlib.sha256(raw.read_bytes()).hexdigest()
    if got != SHA:
        raise SystemExit(f"{raw} has SHA-256 {got}, not {SHA}")
    Image.MAX_IMAGE_PIXELS = None
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).parents[2] / "python/palladion/maps/data/relief.webp"
    Image.open(raw).convert("L").save(out, quality=70, method=6)
    print(out, out.stat().st_size)
