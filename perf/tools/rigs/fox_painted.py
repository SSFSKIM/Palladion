"""A painted fox on four legs: six pictures of an image model, cut from one sheet, that bend with its back, its legs and its tail. A development scene."""
from pathlib import Path

import numpy as np

import palladion as P

SHEET = Path(__file__).parent / "fox/painted.png"
U = 1 / 200  # a pixel of the sheet
CUT = {"torso": (150, 35, 895, 369), "head": (1120, 10, 395, 415), "tail": (15, 490, 700, 280), "foreleg": (1080, 405, 150, 440), "hindleg": (760, 408, 245, 437)}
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


def fading(name, height, part=.1):
    """A painted layer that goes over into nothing at both sides, so that one lies over the end of the next."""
    a = P.ImageMobject(SHEET.parent / f"{name}.png").get_pixel_array().astype(float)
    u = np.linspace(0, 1, a.shape[1])
    a[..., 3] *= np.clip(np.minimum(u, 1 - u) / part, 0, 1)
    return P.ImageMobject(a.astype(np.uint8), height=height)


def leaf(color, x, y, turn):
    """A beech leaf, from its stalk to its tip."""
    t = np.linspace(0, 1, 24)
    w = .075 * np.sin(np.pi * t ** .8)
    edge = [*zip(.34 * t, w), *zip(.34 * t[::-1], -w[::-1])]
    blade = P.Polygon(*((a, b, 0) for a, b in edge), color=color, fill_opacity=1, stroke_width=0)
    return P.Group(blade, P.Line((-.05, 0, 0), (.3, 0, 0), color="#7a3d1e", stroke_width=1.2)).rotate(turn).move_to((x, y, 0))


def layer(name, tiles, height, step=1.0, flips=(1, -1), **at):
    """A painted layer as wide as so many pictures; every other one the other way round, they join."""
    one = at.pop("of", None) or P.ImageMobject(SHEET.parent / f"{name}.png", height=height)
    row = [one.copy().stretch(flips[k % len(flips)], 0) for k in range(tiles)]
    for k, tile in enumerate(row):
        tile.shift((at["left"] + one.width * (.5 + k * step), at["bottom"] - tile.get_bottom()[1], 0))
    return P.Group(*row)


D, GROUND = P.DEGREES, -2.3
scene = P.Scene(fps=24, background="#c9c3d6")
look = P.ValueTracker(-1.5)
eye = P.Spring(.9, .9).follow(look.value)  # where the camera looks along the forest
scene.camera.frame.set_x(eye)
far = layer("far", 2, 9.6, left=-8.9, bottom=-4.6)
trees = layer("trees", 3, 8.0, step=1.06, flips=(1,), left=-9, bottom=-3.4)
ground = layer("ground", 6, 5.4, left=-13, bottom=-4.35)
front = layer("front", 9, 4.6, step=.9, flips=(1,), of=fading("front", 4.6), left=-14, bottom=-4.4)
for g, nearer in ((far, .93), (trees, .55), (front, -.6)):  # what is far goes along with the camera, what is near goes by
    g.set_x(g.get_center()[0] + eye * nearer)
f = fox().scale(.72, about_point=P.ORIGIN).shift((-12.4, GROUND, 0))
shade = P.Ellipse(width=3.6, height=.24, color="#1c1026", fill_opacity=.6, stroke_width=0).set_blur(.12).move_to((f["loin"].live.get_center()[0], GROUND + .02, 0))
sun = P.Rectangle(width=16, height=9, fill_color=P.RadialGradient("#ffdf9e", "#8a6a9a", "#000000", center=(.8, .9, 0), radius=1.4), stroke_width=0, blend="screen", fill_opacity=.4).set_x(eye)
leaves = P.Group(*(leaf(c, x, y, a) for x, y, a, c in ((-6, 4.6, .4, "#d98a35"), (-1.5, 5.4, 2.0, "#e2ad4c"), (2.2, 4.9, 1.0, "#b9542c"), (5.4, 6.6, -.5, "#e2ad4c"), (.6, 7.6, .2, "#d98a35"))))
scene.add(far, trees, ground, shade, f, leaves, front, sun)
fall = P.AnimationGroup(*(one.animate(run_time=6.5 + .7 * k, rate_func=P.linear, path_arc=(-1) ** k * .7).shift((1.1 - .8 * k, -9.5, 0)).rotate((-1) ** k * (4 + k)) for k, one in enumerate(leaves)))

NOSE = {"neck": -30 * D, "head": -4 * D, "tail": -8 * D}
SNIFF = {"back": -20 * D, "neck": -48 * D, "head": 14 * D, "tail": 6 * D}
ALERT = {"back": 5 * D, "neck": 14 * D, "head": -8 * D, "tail": 24 * D}
CROUCH = {"hips": {"shift": (-.35, -.55)}, "back": -7 * D, "neck": -26 * D, "head": 18 * D, "tail": 10 * D}
act = P.Succession(
    P.AnimationGroup(P.Walk(f, by=9.6, mood=["trot", "natural"]), P.Act(f, {.5: f.rest, 2.6: NOSE})),
    P.Act(f, {.45: SNIFF, .75: f.pose(SNIFF) | {"neck": -40 * D}, 1.0: SNIFF, 1.6: f.pose(SNIFF) | {"neck": -42 * D, "head": 8 * D}}), P.Wait(.55),
    P.Act(f, {.16: f.rest | f.pose(ALERT)}), P.Wait(1.1),
    P.Act(f, {.38: f.rest | f.pose(CROUCH)}))
scene.play(act, fall)
scene.play(P.Walk(f, by=38, mood="gallop"), P.Act(f, {.3: f.rest}), look.animate(run_time=3.4).set_value(26))

if __name__ == "__main__":
    P.run(scene)
