"""Pairs for blind judges: two makers' same subject, the one over the other, in random order, with nothing said of who made which.

    python3 pairs.py out-folder seed <subject>:<drawing>,<drawing>... ...        drawings are folders of fr/ without `fr/`; every two of a subject make a pair

Writes pair-000.jpg ... and key.json (which is A, which is B), which stays out of the judges' folder's description. Each row: close, whole, and the turned views."""
import itertools
import json
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

out, seed, HERE = Path(sys.argv[1]), int(sys.argv[2]), Path("fr")
rng, pairs, H = random.Random(seed), [], 430


def row(d):
    ims = [Image.open(HERE / d / f"{n}.jpg").convert("RGB") for n in ("near", "whole")]
    r = Image.open(HERE / d / "round.jpg").convert("RGB")
    if r.width > 400:
        ims.append(r)
    ims = [i.resize((round(i.width * H / i.height), H), Image.LANCZOS) for i in ims]
    p = Image.new("RGB", (sum(i.width for i in ims) + 6 * len(ims), H), "white")
    x = 0
    for i in ims:
        p.paste(i, (x, 0))
        x += i.width + 6
    return p


for one in sys.argv[3:]:
    s, _, ds = one.partition(":")
    for a, b in itertools.combinations(ds.split(","), 2):
        pairs.append((s, *rng.sample([a, b], 2)))
rng.shuffle(pairs)
out.mkdir(parents=True, exist_ok=True)
for k, (s, a, b) in enumerate(pairs):
    a, b = row(a), row(b)
    p = Image.new("RGB", (max(a.width, b.width) + 34, 2 * H + 10), "white")
    d = ImageDraw.Draw(p)
    for y, (n, r) in enumerate((("A", a), ("B", b))):
        p.paste(r, (34, y * (H + 10)))
        d.text((8, y * (H + 10) + H // 2 - 16), n, fill="black", font=ImageFont.load_default(30))
    p.save(out / f"pair-{k:03d}.jpg", quality=88)
Path(str(out) + ".key.json").write_text(json.dumps([dict(pair=k, subject=s, A=a, B=b) for k, (s, a, b) in enumerate(pairs)], indent=0))
print(len(pairs), "pairs")
