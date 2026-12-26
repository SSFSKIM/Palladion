"""The light taken out of the pictures that people are made from: `python3 apart_all.py <out> <picture>...` with a card, beside `apart.py` of tools/things.
Writes <out>/<name>-albedo.png and -normal.png, each of its picture's own size; what is there already stays."""
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from apart import Apart  # noqa: E402
from PIL import Image  # noqa: E402

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
of = {}
for f in map(Path, sys.argv[2:]):
    if not (out / f"{f.stem}-normal.png").exists():
        of.setdefault(Image.open(f).size, []).append(f)
apart = Apart() if of else None
for size, files in of.items():
    for f in files:
        t = time.time()
        for what, im in apart(Image.open(f), ("albedo", "normal"), 20, size).items():
            im.save(out / f"{f.stem}-{what}.png")
        print(f.stem, f"{time.time() - t:.1f} s", flush=True)
