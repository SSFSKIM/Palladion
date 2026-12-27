"""The same person once more with the arms far out, for the mesh: what touches in a picture is one piece in the mesh that is made from it, and a sleeve
that hangs along a coat tears the coat open when the arm goes up.

    python3 stance.py [--seeds 1,2] <name>-figure.png ...      written to ~/pbw/out/pictures/<name>-stance-<seed>_*.png"""
import argparse
import shutil
import time
from pathlib import Path

from comfy import ROOT, Comfy
from pictures import klein

SAY = ("The same person as in the picture, in the same style, with exactly the same face, hair, body, clothes, shoes and colours, now standing in a wide A-pose on a "
       "character model sheet: seen exactly from the front, upright, both arms stretched out straight to the sides and slanting down, each hand far away from the body, "
       "at the height of the waist, with a wide open gap of background between the arm and the side all the way up to the armpit; palms down, fingers straight and "
       "spread, hands empty; the legs apart with background between them, feet pointing forward; a calm face, looking at the camera, lips closed. The clothes hang "
       "plainly. The whole figure from the top of the hair to the soles of the shoes is in the picture with room on every side. "
       "Plain light grey background, no floor line, no shadow, soft even light from the front.")
a = argparse.ArgumentParser()
a.add_argument("pictures", nargs="+", type=Path), a.add_argument("--seeds", default="1,2")
a = a.parse_args()
with Comfy(card_gb=6.3) as comfy:
    for f in a.pictures:
        n, t = f.stem.removesuffix("-figure"), time.time()
        shutil.copy(f, ROOT / "in" / f"{n}-from.png")
        comfy.run(klein(SAY, 1280, 1536, [int(s) for s in a.seeds.split(",")], f"pictures/{n}-stance", [f"{n}-from.png"]))
        print(f"{n} {time.time() - t:.1f} s", flush=True)
