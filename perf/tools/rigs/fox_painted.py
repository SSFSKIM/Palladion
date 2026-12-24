"""A painted fox on four legs: six pictures of an image model, cut from one sheet, that bend with its back, its legs and its tail. A development scene."""
from pathlib import Path

import numpy as np

import palladion as P

SHEET = Path(__file__).parent / "fox/painted.png"
U = 1 / 200  # a pixel of the sheet
CUT = {"torso": (150, 35, 895, 380), "head": (1120, 10, 395, 415), "tail": (15, 490, 700, 280), "foreleg": (1080, 395, 155, 450), "hindleg": (760, 395, 245, 450)}
AT = {"torso": ((300, 300), (0, 398), 1.0), "head": ((1205, 290), (655, 575), .92), "tail": ((680, 585), (-95, 470), .88), "foreleg": ((1158, 470), (490, 388), 1.07),
      "hindleg": ((885, 478), (0, 398), 1.12)}  # a pixel of the sheet, where it lies on the fox in pixels from the ground under its hips, and how large


def there(name, x, y):
    """Where a pixel of the sheet is on the fox."""
    (px, py), (ax, ay), size = AT[name]
    return ((ax + (x - px) * size) * U, (ay - (y - py) * size) * U)


def painted(name, far=False):
    x, y, w, h = CUT[name]
    part = P.ImageMobject(SHEET, crop=CUT[name], height=h * AT[name][2] * U)
    if far:  # the legs behind stand in its shade
        a = part.get_pixel_array().astype(float)
        a[..., :3] += (np.array([52, 30, 58]) - a[..., :3]) * .45
        part = P.ImageMobject(a.astype(np.uint8), height=part.height)
    return part.shift((*there(name, x + w / 2, y + h / 2), 0))


def fox():
    j = {"hips": (0, 2.2), "loin": (1.2, 2.3), "chest": (2.4, 2.15), "neck": (2.95, 2.5), "head": there("torso", 960, 125)}
    j |= {n: there("hindleg", *p) for n, p in {"hip": (885, 478), "knee": (935, 600), "hock": (797, 690), "hind paw": (850, 822)}.items()}
    j |= {n: there("foreleg", *p) for n, p in {"shoulder": (1158, 470), "elbow": (1148, 590), "wrist": (1146, 752), "fore paw": (1178, 822)}.items()}
    j |= {f"t{k}": there("tail", *p) for k, p in enumerate([(680, 585), (520, 612), (350, 628), (190, 630), (40, 676)])}
    f = P.Rig(joints=j, profile="right", alive=1, sides=("hindleg", "foreleg"), loose={"tail": P.Spring(1.5, .24, weight=.08, inertia=1.2)},
              chains={"back": "hips loin chest neck head", "tail": "hips t0 t1 t2 t3 t4", "hindleg": ["hips", "hip", "knee", "hock", "hind paw"],
                      "foreleg": ["chest", "shoulder", "elbow", "wrist", "fore paw"]})
    for side in ("left", "right"):
        if side == "right":
            f.add(painted("tail"), on="tail")
            f.add(painted("torso"), on="back")
        for leg in ("hindleg", "foreleg"):
            f.add(painted(leg, far=side == "left"), on=f"{side} {leg}")
    f.add(painted("head"), on="head")
    return f


scene = P.Scene(fps=24, background="#b9c4a4")
d = fox().scale(.9, about_point=P.ORIGIN).shift((-3, -2.4, 0))
scene.add(d)
scene.wait(.5)
scene.play(P.Walk(d, by=3))

if __name__ == "__main__":
    P.run(scene)
