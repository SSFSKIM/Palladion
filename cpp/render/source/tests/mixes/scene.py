"""The scene of one package of mixes: MIXES is a JSON list of lists of things' names (things.py), each there for HOLD frames.
With PANNED it is flat, and its camera moves over it."""

import json
import os
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[5] / "python"), str(Path(__file__).resolve().parent)]

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from things import THINGS  # noqa: E402

FPS, HOLD = 30, 16  # as long as what stands still has to stand about a frame to be kept as a picture (scene/src/layers.h, kReach), and more


def build(mixes, panned):
    s = P.Scene(fps=FPS, background="#26313f")
    if panned:
        s.camera.frame.move_to((.8*X.sin(2*P.time()), 0, 0))
    else:
        s.camera.set(look_at=(0, 0, 1), distance=9, azimuth=(-70 + 10*X.sin(P.time()))*P.DEGREES, elevation=18*P.DEGREES)
    made = {name: THINGS[name].make() for name in dict.fromkeys(n for mix in mixes for n in mix)}

    def turn(names, there):
        for name in names:
            x = made[name]
            x(s, there) if callable(x) and not isinstance(x, P.Mobject) else s.add(x) if there else s.remove(x)

    before = []
    for mix in mixes:
        turn([n for n in before if n not in mix], False), turn([n for n in mix if n not in before], True)
        s.wait(HOLD / FPS)
        before = mix
    return s


if __name__ == "__main__":
    P.run(build(json.loads(os.environ["MIXES"]), bool(os.environ.get("PANNED"))))
