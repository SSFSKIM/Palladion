"""A mesh painted from all round at once: its sides stand on one sheet, which the picture model redraws as a whole, so that they are one thing;
then each side by itself, larger, from its place on the sheet.

    python3 together.py subjects.toml name ... [--sides 0:8,60:8,...] [--across 3] [--cell 640] [--again 1]
Writes things/together/<name>/: sheet-was.png, sheet.png, <k>.png, texture.png, sure.png, check.png (four sides that were never painted).
"""
import argparse
import shutil
import sys
import time
import tomllib
from pathlib import Path

import numpy as np
from PIL import Image

from allround import HERE, Thing, redrawn

sys.path.insert(0, str(HERE.parent / "gen-things"))
import onto  # noqa: E402
from comfy import ROOT, Comfy  # noqa: E402

SHEET = (
    "The first picture is a sheet with {n} views of one computer model of {what}, seen from the front, from both sides and from behind. Make each view a real photograph of the same single subject, "
    "in exactly the same place on the sheet, with the same outline, pose and size: nothing moves and nothing is added. The surface gets its real fine detail as in the second picture, of the same fineness and colours in all views. "
    "Seen from behind there is no face and no eye. Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere, no text, no lines."
)
LARGER = (
    "A real photograph of {what}, enlarged. Make it sharp: the same picture in exactly the same position, outline, pose, colours and pattern, with the real finest detail of its surface; nothing moves and nothing is added. "
    "Flat, even, shadowless light, plain light grey background."
)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("words", type=Path), a.add_argument("names", nargs="+"), a.add_argument("--size", type=int, default=4096), a.add_argument("--cell", type=int, default=640), a.add_argument("--across", type=int, default=3)
    a.add_argument("--sides", default="0:8,60:8,-60:8,180:20,120:8,-120:8"), a.add_argument("--again", type=int, default=1), a.add_argument("--high", type=int, default=1024), a.add_argument("--seed", type=int, default=1), a.add_argument("--card-gb", type=float, default=8)
    a = a.parse_args()
    who = tomllib.loads(a.words.read_text())
    sides = [tuple(map(float, s.split(":"))) for s in a.sides.split(",")]
    with Comfy(card_gb=a.card_gb) as comfy:
        for n in a.names:
            t0 = time.time()
            thing, folder = Thing(HERE / "glb" / f"{n}.glb", who[n].get("smooth", 40 if who[n]["kind"] == "animal" else 0)), HERE / "together" / n
            folder.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
            what = who[n]["shot"].split(", lying")[0].split(", on a")[0].replace("the head of ", "")
            blurred = np.asarray(Image.fromarray(thing.texture).resize((a.size, a.size), Image.BICUBIC)).astype(np.float32)
            cameras = [onto.camera(thing.points, *s) for s in sides]
            page = Image.new("RGB", (a.across * a.cell, -(-len(sides) // a.across) * a.cell), (200, 202, 205))
            spot = lambda k: (k % a.across * a.cell, k // a.across * a.cell)  # noqa: E731
            for k, c in enumerate(cameras):
                page.paste(Image.fromarray(thing.drawn(c, blurred, a.cell)[0].clip(0, 255).astype(np.uint8)), spot(k))
            page.save(folder / "sheet-was.png"), page.save(ROOT / "in" / f"{n}-sheet.png")
            files = comfy.run(redrawn(SHEET.format(n=len(sides), what=what), f"{n}-sheet.png", f"{n}-first.png", None, a.seed, f"together/{n}-sheet", *page.size))
            new = Image.open(next(iter(files.values()))[0]).convert("RGB")
            new.save(folder / "sheet.png")
            print(f"{n}: the sheet, {time.time() - t0:.0f} s", flush=True)
            layers = onto.Layers(thing.points, thing.faces, thing.normals, thing.uv, a.size)
            for k, c in enumerate(cameras):
                x, y = spot(k)
                one = new.crop((x, y, x + a.cell, y + a.cell)).resize((a.high, a.high), Image.LANCZOS)
                if a.again:
                    one.save(ROOT / "in" / f"{n}-cell.png")
                    files = comfy.run(redrawn(LARGER.format(what=what), f"{n}-cell.png", None, None, a.seed + k, f"together/{n}-{k}", a.high, a.high))
                    one = Image.open(next(iter(files.values()))[0]).convert("RGB")
                one.save(folder / f"{k}.png")
                share = layers.add(c, np.asarray(one), light=.22)
                print(f"{n} {sides[k]}: {share * 100:.0f}% seen, {time.time() - t0:.0f} s", flush=True)
            texture, sure = layers.texture(blurred)
            Image.fromarray(texture.clip(0, 255).astype(np.uint8)).save(folder / "texture.png"), Image.fromarray((sure * 255).astype(np.uint8)).save(folder / "sure.png")
            Image.fromarray(np.concatenate([thing.drawn(onto.camera(thing.points, *s), texture, 768)[0] for s in ((30, 8), (-30, 8), (90, 8), (150, 25))], 1).clip(0, 255).astype(np.uint8)).save(folder / "check.png")
            print(f"{n}: done, {time.time() - t0:.0f} s", flush=True)


if __name__ == "__main__":
    main()
