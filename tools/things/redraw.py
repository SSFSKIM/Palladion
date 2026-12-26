"""The same view of a thing drawn again by the picture model, which keeps the place of everything and gives the surface back what the mesh has lost.

    python3 redraw.py subjects.toml rabbit=view.png ... [--from picture.png]   -> out/pictures/<name>-redrawn-<seed>
"""
import argparse
import shutil
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gen-things"))
from comfy import ROOT, Comfy  # noqa: E402
from pictures import klein  # noqa: E402

SAY = {
    "even": "The first picture is a computer model of {}. Make it a real photograph of the same thing in exactly the same position, outline, pose and framing: nothing moves, nothing is added. The surface gets its real fine detail as in the second picture, seen from near. Flat, even, shadowless light from all sides, plain light grey background, sharp everywhere.",
    "film": "The first picture is a computer model of {}. Make it a real photograph of the same thing in exactly the same position, outline, pose and framing: nothing moves. The surface gets its real fine detail as in the second picture. Close shot from a finished feature film: a large soft window from the left, a cool edge of light from behind, dark background.",
}
a = argparse.ArgumentParser()
a.add_argument("words", type=Path), a.add_argument("views", nargs="+"), a.add_argument("--seeds", default="1"), a.add_argument("--light", default="even")
a = a.parse_args()
who = tomllib.loads(a.words.read_text())
with Comfy(card_gb=6.3) as comfy:
    for v in a.views:
        n, view = v.split("=")
        shutil.copy(view, ROOT / "in" / f"{n}-view.png"), shutil.copy(ROOT / f"tmp/th/{n}.png", ROOT / "in" / f"{n}-first.png")
        comfy.run(klein(SAY[a.light].format(who[n]["shot"].split(", lying")[0].split(", on a")[0]), 1536, 864, [int(s) for s in a.seeds.split(",")], f"pictures/{n}-redrawn-{a.light}", [f"{n}-view.png", f"{n}-first.png"]))
        print(n, flush=True)
