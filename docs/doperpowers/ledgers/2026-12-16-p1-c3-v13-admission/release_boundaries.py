"""Reproduce test_bake_lifecycle._FRAMES using CE 0.20.1, from the repo root.

python -I -B docs/doperpowers/ledgers/2026-12-16-p1-c3-v13-admission/release_boundaries.py
Each drawn row is the updated dot's x, y, fill opacity and presence.
"""

import functools
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path("tests/parity/generators").resolve()))
import updater_calls as u
from manim import Dot, FadeIn, RIGHT, UP

assert u.manim.__version__ == "0.20.1"
u.FPS = 10


def follow_of(e, m):
    m.set_y(e.get_y())


def record(mode):
    def build(sc):
        d = Dot()
        e = Dot(UP) if mode == "branch" else Dot()
        u.watch({"d": d, "e": e} if mode != "detach" else {"d": d})
        if mode == "branch":
            def follow(m, dt):
                if e.get_x() > .5:
                    m.shift(RIGHT * dt)

            d.add_updater(follow)
            sc.add(d, e)
            u.item(sc, "play", 1, e.animate.shift(RIGHT))
            u.item(sc, "wait", .3)
        elif mode == "fade":
            e.add_updater(lambda m: d.set_x(1.0))
            sc.add(d, e)
            u.item(sc, "wait", .2)
            u.item(sc, "play", 1, FadeIn(d))
            u.item(sc, "wait", .2)
        elif mode == "detach":
            def right(m, dt):
                m.shift(RIGHT * dt)

            d.add_updater(right)
            sc.add(d)
            u.item(sc, "wait", .2)
            d.remove_updater(right)
            u.item(sc, "play", .2, d.animate.shift(UP))
        else:
            def follow(m):
                m.set_y(e.get_y())

            d.add_updater(functools.partial(follow_of, e) if mode == "partial" else follow)
            if mode == "nudge":
                d.add_updater(lambda m: m.shift(RIGHT * .1))
            else:
                d.add_updater(lambda m: m.set_fill(opacity=.5))
            sc.add(d, e)
            u.item(sc, "play", .3, e.animate.shift(UP))

    u.run(build, {})
    return [[float(row[i]) for i in [0, 1, 8, 14]]
            for row, phase in zip(u.R["rows"]["d"], u.R["phase"], strict=True) if phase == "frame"]


if __name__ == "__main__":
    print(json.dumps({name: record(name) for name in ("branch", "shade", "partial", "nudge", "fade", "detach")}))
