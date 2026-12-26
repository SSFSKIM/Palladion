"""One cause after another mended by hand, on a view whose redrawn picture was taken apart (`apart.py`).   N=strawberry WHAT=colour,relief,gloss,inside"""
import os

import numpy as np

import palladion as P
from coat import strand, view
from near import E, film

N, WHAT = E("N"), E("WHAT", "").split(",")
eye, right, over, back, half = view(E)
d = np.load(E("TABLE_OF"))
pic = lambda m: f"apart/{N}-redrawn-even-1-{m}.png"  # noqa: E731
seen = dict(colour=f"apart/{N}-filled{E('TAG', '')}.png", normal=pic("normal"), eye=tuple(eye), right=tuple(right), up=tuple(over), ahead=tuple(-back), wide=2 * half,
            relief=float(E("RELIEF", "1")) if "relief" in WHAT else 0.0, rough=float(E("ROUGH", ".6")))
look = lambda name, **more: P.ShaderMaterial("mend.slang", name, **more)  # noqa: E731
mesh = P.Mesh(d["points"], d["faces"], normals=d["normals"], material=None if "inside" in WHAT else look("Seen", **seen))
more = []
if "eye" in WHAT:
    more.append(P.Sphere(radius=float(d["radius"]), material=look("Ball", colour="#120a06", rough=.06)).move_to(tuple(d["ball"])))
if "coat" in WHAT:
    rng = np.random.default_rng(5)
    light = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)  # noqa: E731
    tint = d["tint"]
    tips = np.where(rng.random((len(tint), 1)) < .3, np.minimum(1, tint * 1.5 + .06), tint * 1.05).clip(0, 1)
    # A strand is never drawn thinner than SEEN pixels: they are fewer by as much as they are wider, so that together they cover the same.
    thin, pixel = float(E("THIN", ".02")), float(E("SHOTWIDE", E("WIDE"))) / 1920
    own = 2 * thin * float(np.median(d["size"]))
    wider = max(1.0, float(E("SEEN", "0")) * pixel / own)
    many = int(len(tint) / wider)
    print(f"strands {many} of {len(tint)}, {wider:.2f} times as wide")
    d = {k: d[k][:many] if k in ("place", "turn", "size", "tint", "skin") else d[k] for k in d.files}
    tint, tips = d["tint"], tips[:many]
    ps, fs = strand(thin=thin * wider, points=7 if wider < 2 else 4)
    rows = P.Rows(place=d["place"], turn=d["turn"], size=d["size"], **{f"{n}{i}": v[:, i] for n, v in (("c", light(tint)), ("t", light(tips)), ("n", d["skin"])) for i in range(3)})
    more.append(P.Copies(lambda r: P.Mesh(ps, fs, material=look("Hair", colour=(r.c0, r.c1, r.c2), tip=(r.t0, r.t1, r.t2), skin=(r.n0, r.n1, r.n2), rough=.5, own=.45)), rows))
inside = lambda lamps: look("SeenInside", lamps=lamps, shine=float(E("SHINE", "1")), far=tuple(float(v) for v in E("FAR", ".5,.12,.06").split(",")), **seen)  # noqa: E731
scene = film(mesh, *more, look=[float(v) for v in E("SHOTLOOK", E("LOOK")).split(",")], wide=float(E("SHOTWIDE", E("WIDE"))), lit=float(E("WIDE")), turns=float(E("TURNS", "0")), seconds=float(E("SECONDS", "1")), up=float(E("UP", "6")), side=float(E("SIDE", "0")), table=E("TABLE", "1") == "1", inside=inside if "inside" in WHAT else None)
if __name__ == "__main__":
    P.run(scene)
