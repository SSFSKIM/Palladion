"""Models everything once and keeps it: `python3 make.py` writes shapes/, which scene.py reads; `python3 make.py oar` one of them."""

import os
from pathlib import Path
import sys
import time

import sculpt as S  # first: it says how many threads numpy may take
import numpy as np

import cloth
import crew
import river
from river import SEATS

HERE, V = Path(__file__).resolve().parent, crew.V
# Who stands in the boat: which man, where, how far turned from the bow, how tall. The benches are the rowers'.
STAND = [(0, -2.75, -.55, .1, 1.0), (1, -2.7, .5, -.2, .97), (3, -3.3, .02, .15, 1.02), (2, -3.75, -.62, 0, .99), (0, -3.85, .52, .3, 1.03),
         (1, -4.35, -.08, -.15, 1.0)]
FLOOR = .12


def placed(shape, x, y, z, turn=0.0, size=1.0):
    v, f, c = shape
    return v*size @ S.rot("z", turn).T + V(x, y, z), f, c


THEIRS = ([(2, 3.45, .1, .1, 1.0), (0, 2.75, -.4, -.1, 1.0), (0, -2.7, -.5, .1, 1.0), (2, -2.75, .45, -.2, .98), (3, -3.4, 0, .15, 1.0), (0, -3.95, -.5, 0, 1.0), (2, -4.0, .45, .2, 1.02),
           (1, -4.9, .05, .1, 1.0)],
          [(3, 3.5, -.1, -.1, 1.0), (2, -2.65, -.45, .2, 1.0), (0, -2.7, .5, 0, 1.0), (1, -3.3, .0, -.1, 1.0), (2, -3.8, -.5, .1, .98), (0, -4.3, .3, .1, 1.0)])


def boatload(which):
    """A boat of the others, with its men, for far away: one mesh, but for its oars and its light."""
    men = [crew.soldier(k, cell=.02, fine=.01, far=.036) for k in range(4)]
    rows = [(k, s, crew.rower(k, s, cell=.02, fine=.01)) for k, s in (((0, 1), (1, -1), (2, 1), (3, -1), (1, 1), (0, -1), (3, 1), (2, -1)) if which else ((2, 1), (0, -1), (1, 1), (2, -1), (0, 1), (3, -1), (2, 1), (1, -1)))]
    parts = [S.coarser(*river.hull(81, 1), .05)]
    parts += [placed(men[k], x, y, .54 if abs(x) > 3 and x > 0 or x < -4.2 else FLOOR, a, s) for k, x, y, a, s in THEIRS[which]]
    parts += [S.coarser(crew.strokes(v, w, s, 4)[1] + V(SEATS[i//2], 0, 0), f, c, .036) for i, (_, s, (v, f, c, w)) in enumerate(rows)]
    return S.join(*parts)


def everything():
    """Name by name, what makes it."""
    def general(part):
        parts, _, top = crew.washington()
        if part == "brass":
            return S.join(*parts[-2:])
        return S.snowed(*S.join(*(top if part == "head" else parts[:-2])), much=.36, scale=.045, low=.66)

    def cloak():
        place, faces = cloth.cloak(crew.washington()[1])
        return place, faces, np.zeros((place.shape[1], 3))
    out = {"hull": river.hull, "oar": river.oar, "boatload0": lambda: boatload(0), "boatload1": lambda: boatload(1), "cloak": cloak, "flag": cloth.colours, "general": lambda: general("body"), "genhead": lambda: general("head"), "brass": lambda: general("brass")}
    out |= {n: lambda i=i: river.lantern()[i] for i, n in enumerate(("tin", "wax", "flame"))}
    out |= {f"floe{k}": lambda k=k: river.floe(k) for k in range(6)} | {f"tree{k}": lambda k=k: river.tree(k + 1) for k in range(3)}
    out |= {f"flake{k}": lambda k=k: river.flake(k) for k in range(3)}
    out["ensign"] = crew.ensign
    out |= {f"man{k}": lambda k=k: crew.soldier(k) for k in range(4)}
    out |= {f"rower{k}{'lr'[s < 0]}": lambda k=k, s=s: crew.rower(k, s) for k in range(4) for s in (1, -1)}
    return out


def make(name):
    t = time.time()
    v, f, c, *w = everything()[name]()
    os.makedirs(HERE / "shapes", exist_ok=True)
    np.savez_compressed(HERE / "shapes" / f".{name}.npz", v=np.asarray(v, np.float32), f=np.asarray(f, np.int32), c=np.clip(c, 0, 1).astype(np.float32),
                        **({"w": w[0]} if w else {}))
    os.replace(HERE / "shapes" / f".{name}.npz", HERE / "shapes" / f"{name}.npz")
    print(f"{name:10} {len(f):8} faces {time.time() - t:6.1f} s", flush=True)


if __name__ == "__main__":
    for name in sys.argv[1:] or everything():
        make(name)
