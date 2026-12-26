"""All sides of a thing redrawn on one sheet, so that they are the same thing: the picture model sees them together.

    python3 sheet.py subjects.toml round-folder name ... [--across 3] [--cell 640] [--seeds 1]
Reads <round-folder>/<name>/<k>.png, writes out/pictures/<name>-sheet-<seed>_*.png and tmp/sheets/<name>-in.png, sides in rows.
"""
import argparse
import sys
import time
import tomllib
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gen-things"))
from comfy import ROOT, Comfy  # noqa: E402
from pictures import klein  # noqa: E402

SAY = (
    "The first picture is a sheet of {n} views of one computer model of {what}, turned further from view to view. Make each view a real photograph of the same single subject, "
    "in exactly the same place, outline, pose and size on the sheet: nothing moves, nothing is added, no text, no lines between the views. The surface gets its real fine detail as in the second picture, "
    "and is the same in all views. Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere."
)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("round", type=Path), a.add_argument("names", nargs="+")
    a.add_argument("--across", type=int, default=3), a.add_argument("--cell", type=int, default=640), a.add_argument("--seeds", default="1"), a.add_argument("--sides", default="0,1,2,3,4,5")
    a.add_argument("--card-gb", type=float, default=8)
    a = a.parse_args()
    who = tomllib.loads(a.words.read_text())
    sides = [int(s) for s in a.sides.split(",")]
    down = -(-len(sides) // a.across)
    (ROOT / "tmp/sheets").mkdir(parents=True, exist_ok=True)
    with Comfy(card_gb=a.card_gb) as comfy:
        for n in a.names:
            page = Image.new("RGB", (a.across * a.cell, down * a.cell), (200, 202, 205))
            for k, s in enumerate(sides):
                page.paste(Image.open(a.round / n / f"{s}.png").convert("RGB").resize((a.cell, a.cell), Image.LANCZOS), (k % a.across * a.cell, k // a.across * a.cell))
            page.save(ROOT / "in" / f"{n}-sheet.png"), page.save(ROOT / "tmp/sheets" / f"{n}-in.png")
            Image.open(ROOT / f"tmp/th/{n}.png").save(ROOT / "in" / f"{n}-first.png")
            t = time.time()
            text = SAY.format(n=len(sides), what=who[n]["shot"].split(", ")[0].split(" on a")[0])
            comfy.run(klein(text, *page.size, [int(s) for s in a.seeds.split(",")], f"pictures/{n}-sheet", [f"{n}-sheet.png", f"{n}-first.png"]))
            print(n, page.size, f"{time.time() - t:.1f} s", flush=True)


if __name__ == "__main__":
    main()
