"""Frame values from Manim CE 0.20.1 for plays with Python steps.

Regenerate via the release's environment: python -I -B test_bake_lifecycle.py
The recorder uses the release's own Scene.render with the same raster stub as
tests/parity/generators/updater_calls.py. Both spellings run the same callbacks.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve()
VALUES = HERE.with_suffix(".json")
FPS = 10
CASES = ("counter", "drift", "copy", "write", "skip", "group", "scratch", "mixture", "read",
         "fade_in", "fade_out", "group_hold", "bound")


def _actors(p, c, name):
    a, b, d = p.Dot(), p.Dot(c.UP), p.Dot(c.DOWN)
    state = {"n": 0}
    actors = [a, b, d]

    def drift(m, dt):
        state["n"] += 1
        m.shift(c.RIGHT * (dt + state["n"] * 0.01))

    def tick(m, dt):
        m.other.shift(c.RIGHT * (0.1 + dt))

    def push(m, dt):
        state["n"] += 1
        if name != "skip" or state["n"] % 2:
            a.shift(c.RIGHT * (0.25 + dt))
        m.set_x(a.get_x())

    def advance(m, dt):
        m.shift(c.RIGHT * dt)

    def measure(m, dt):
        m.set_x(p.Dot(c.RIGHT * (a.get_x() + 0.5)).get_x())

    def follow(m, dt):
        m.set_x(float(a.get_x()))

    class Gas:
        def __init__(self, molecule):
            self.molecule = molecule
            self.ticks = 0

        def step(self, m, dt):
            self.ticks += 1
            self.molecule.shift(c.RIGHT * self.ticks / 32)

    def count(m, dt):
        state["n"] += 1
        b.set_x(state["n"] / 10)

    if name in ("drift", "mixture", "fade_in", "fade_out"):
        a.add_updater(drift)
    elif name == "bound":
        a.add_updater(Gas(a).step)
    elif name == "counter":
        a.add_updater(count)
    elif name == "copy":
        a.other = b
        a.add_updater(tick)
    if name in ("write", "skip", "mixture"):
        b.add_updater(push)
    if name in ("group", "mixture", "group_hold"):
        g = p.VGroup(b, d)
        g.add_updater(advance)
        actors = [a, g]
    if name in ("scratch", "mixture"):
        d.add_updater(measure)
    if name == "read":
        b.add_updater(follow)
    # .animate's target is constructed only once the updaters are attached.
    if name == "fade_in":
        actors = [b, d]
        change = p.FadeIn(a, run_time=0.5)
    elif name == "fade_out":
        change = p.FadeOut(a, run_time=0.5)
    else:
        change = (g if name == "group_hold" else a).animate(run_time=0.5).shift(2 * c.RIGHT)
    return actors, {"a": a, "b": b, "d": d}, change


def _record():
    sys.path.insert(0, str(HERE.parents[4] / "tests/parity/generators"))
    import updater_calls as u

    assert u.manim.__version__ == "0.20.1"
    u.FPS = FPS
    cases = {}
    for name in CASES:
        def build(scene):
            actors, watched, change = _actors(u.manim, u.manim, name)
            u.watch(watched)
            scene.add(*actors)
            u.item(scene, "play", 0.5, change)
            u.item(scene, "wait", 0.3)

        u.run(build, {})
        cases[name] = {key: [[round(float(v), 12) for v in row] if row[-1] else None
                             for phase, row in zip(u.R["phase"], rows, strict=True) if phase == "frame"]
                       for key, rows in u.R["rows"].items()}
    VALUES.write_text(json.dumps(cases, sort_keys=True, separators=(",", ":")) + "\n")


if __name__ == "__main__":
    _record()
else:
    import pytest
    import palladion as p
    from palladion.animation import bake
    from palladion.theme import constants as c
    from palladion.timeline import Scene, Sequential, Wait

    from . import golden
    from .test_bake_parity import _state

    def _scene(name, clock):
        actors, watched, change = _actors(p, c, name)
        for k, m in watched.items():
            m.node.key = k
        sc = Scene(fps=FPS, **clock)
        sc.add(*actors)
        sc.timeline = Sequential(change, Wait(0.3))
        return sc, watched

    @pytest.mark.parametrize("name", CASES)
    @pytest.mark.parametrize("clock", [{}, {"frame_clock": "manim"}], ids=["default", "manim"])
    def test_release_values(pld_ir, tmp_path, name, clock):
        s, _ = _scene(name, clock)
        samples = bake.record(s)
        s, watched = _scene(name, clock)
        bake.provide(s, samples)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        for k, want in json.loads(VALUES.read_text())[name].items():
            assert len(ev.frames) in (len(want), len(want) + 1)
            for f, row in enumerate(want):
                got = _state(ev, [(watched[k], k)], f)
                if row is None:
                    assert not got[-1]
                else:
                    np.testing.assert_allclose(got, row, rtol=0, atol=1e-6, err_msg=f"{k} in {name} at {f}")
