"""The boy of `boy.py`, the same rig and the same acting, with his parts painted: pictures of an image model, cut from one sheet, that bend with his
arms and legs, his tunic and his hair. A development scene."""
from pathlib import Path

import numpy as np

import palladion as P

HERE = Path(__file__).parent
CUT = {"head": (195, 60, 215, 240), "hair": (540, 15, 350, 285), "tunic": (1045, 27.083, 237.083, 332.083), "arm": (140, 400, 85, 400), "bare": (140, 400, 85, 300), "belt": (315, 420, 235, 80),
       "tail": (560, 380, 150, 445), "tail2": (800, 390, 85, 250), "leg": (990, 405, 160, 420), "hand": (1225, 495, 185, 205)}
DRAWN = {"head": (195, 60), "hair": (540, 15), "tunic": (1050, 30), "arm": (140, 400), "bare": (140, 400), "belt": (320, 420), "tail": (565, 385), "tail2": (800, 390), "leg": (995, 405),
         "hand": (1225, 495)}  # where the drawings of `boy.py`, whose pixels its places are told by, lie on the same sheet


def painted(name, pixel, at, size):
    """`boy.py`'s own `piece`, from the painted sheet."""
    (x, y, w, h), (x0, y0) = CUT[name], DRAWN[name]
    there = lambda a, b: (at[0] + (a - pixel[0]) * size, at[1] - (b - pixel[1]) * size, 0)  # noqa: E731
    own = {"tunic": "boy/painted-tunic.png"}.get(name)  # finer, and painted again with his bare shoulder in the armhole
    part = P.ImageMobject(HERE / own, height=h * size) if own else P.ImageMobject(HERE / "boy/painted.png", crop=CUT[name], height=h * size)
    return part.shift(there(x - x0 + w / 2, y - y0 + h / 2)), there


def with_hand(name):
    """His arm with one of three hands, painted in register with it."""
    size, (x, y), (w, h) = .00118, {"open": (100, 390)}.get(name, (115, 390)), {"open": (170, 450)}.get(name, (140, 420))
    there = (.004 + (x + w / 2 - 176) * size, .855 - (y + h / 2 - 439) * size, 0)  # his shoulder is at (176, 439) on the sheet
    return P.ImageMobject(HERE / f"boy/painted-arm-{name}.png", height=h * size).shift(there)


def shade(part):
    """The same limb on his far side."""
    a = part.get_pixel_array().astype(float)
    a[..., :3] += (np.array([59, 33, 69]) - a[..., :3]) * .42
    return P.ImageMobject(a.astype(np.uint8), height=part.height).move_to(part)


told = (HERE / "boy.py").read_text().replace("__file__", repr(str(HERE / "boy.py")))
head, body = told.split("leg, LEG = piece(")
exec(compile(head, "boy.py", "exec"))
piece, dark = painted, shade
BARE = next(line for line in body.splitlines() if line.startswith("tunic.select"))
body = body.replace('for gap in list(hair.select(".green")):\n    gap.set_opacity(0)\n', "").replace(BARE, "").replace('fill_color="#db9355"', 'fill_color="#a8603a"').replace('background="#fbf5e6"', 'background="#d9d2bd"').replace("#f4d7b0", "#b99a78")
body = body.replace("lid = P.", """arm = P.Drawings({n: with_hand(n) for n in ("relaxed", "fist", "open")})  # a walk has them relaxed, a run closes them, a pose says the open one
for part in (arm, hair, belt):  # each darkens what of him it lies on
    part.set_shadow(P.Shadow(atop=True, color="#2c1024", opacity=.5, blur=.06, offset=(-.05, -.07)))
lid = P.""")
far = P.Drawings({n: shade(with_hand(n)) for n in ("relaxed", "fist")})
was = next(line for line in body.splitlines() if "\"closed\": arm" in line)
body = body.replace(was, "boy.add(arm, on=\"right arm\", name=\"right hand\")").replace("boy.add(dark(arm), on=\"left arm\")", "boy.add(far, on=\"left arm\", name=\"left hand\")")
exec(compile("leg, LEG = piece(" + body.split("if __name__")[0], "boy.py", "exec"))

if __name__ == "__main__":
    P.run(scene)
