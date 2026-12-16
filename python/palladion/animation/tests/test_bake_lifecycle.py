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
         "fade_in", "fade_out", "group_hold", "bound", "detach", "detach_offset")


def _rate(t):
    return 0.25 + 0.75 * t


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
        x = a.get_x() + 0.5
        m.set_x(x if name == "direct" else p.Dot(c.RIGHT * x).get_x())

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
    if name in ("scratch", "direct", "mixture"):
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
    if name.startswith("detach"):
        b.add_updater(push)
        if name == "detach_offset":
            change = a.animate(run_time=0.5, rate_func=_rate).shift(2 * c.RIGHT)
    return actors, {"a": a, "b": b, "d": d}, change, push


def _counter(right):
    hits = 0

    def tick(m, dt):
        nonlocal hits
        hits += 1
        m.shift(right * (hits / 32 + dt))

    return tick


def _record():
    sys.path.insert(0, str(HERE.parents[4] / "tests/parity/generators"))
    import updater_calls as u

    assert u.manim.__version__ == "0.20.1"
    u.FPS = FPS
    cases = {}
    for name in CASES:
        def build(scene):
            actors, watched, change, push = _actors(u.manim, u.manim, name)
            u.watch(watched)
            scene.add(*actors)
            if name.startswith("detach"):
                u.item(scene, "wait", 0.4)
                watched["b"].remove_updater(push)
                # Build the target after, not before, the wait's final zero call.
                kw = {"rate_func": _rate} if name == "detach_offset" else {}
                change = watched["a"].animate(run_time=0.5, **kw).shift(2 * u.RIGHT)
            u.item(scene, "play", 0.5, change)
            u.item(scene, "wait", 0.3)

        u.run(build, {})
        cases[name] = {key: [[round(float(v), 12) for v in row] if row[-1] else None
                             for phase, row in zip(u.R["phase"], rows, strict=True) if phase == "frame"]
                       for key, rows in u.R["rows"].items()}
    for name in ("line", "item", "line_resume", "item_resume", "stateful"):
        def family(scene):
            child = u.Dot()
            parent = u.VGroup(child)
            child.add_updater(_counter(u.RIGHT) if name == "stateful" else lambda m, dt: m.shift(u.RIGHT * dt))
            u.watch({"c": child})
            scene.add(parent)
            if name in ("line", "stateful"):
                parent.suspend_updating(recursive=False)
                u.item(scene, "wait", 0.3)
            elif name == "item":
                u.item(scene, "wait", 0.1)
                parent.suspend_updating(recursive=False)
                u.item(scene, "wait", 0.2)
            else:
                if name == "item_resume":
                    u.item(scene, "wait", 0.2)
                parent.suspend_updating()
                u.item(scene, "wait", 0.2)
                child.resume_updating()
                u.item(scene, "wait", 0.2)

        u.run(family, {})
        cases[name] = [round(float(row[0]), 12) for row, phase in zip(u.R["rows"]["c"], u.R["phase"], strict=True)
                       if phase == "frame"]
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
        actors, watched, change, push = _actors(p, c, name)
        for k, m in watched.items():
            m.node.key = k
        sc = Scene(fps=FPS, **clock)
        sc.add(*actors)
        before = (Wait(0.4), p.RemoveUpdater(watched["b"], push)) if name.startswith("detach") else ()
        sc.timeline = Sequential(*before, change, Wait(0.3))
        return sc, watched

    def compare_child(sc, name, pld_ir, tmp_path):
        with bake.forced(sc):
            bake.provide(sc, bake.record(sc))
            ev = golden.Evaluated(pld_ir, sc, tmp_path)
        want = json.loads(VALUES.read_text())[name]
        assert len(ev.frames) == len(want) + 1
        np.testing.assert_allclose([ev.prop("c", "translation", k)[0] for k in range(len(want))],
                                   want, rtol=0, atol=1e-9)

    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_suspended_parent_still_steps_a_members_counter(pld_ir, tmp_path, clock):
        child = p.Dot()
        child.node.key = "c"
        parent = p.VGroup(child)
        child.add_updater(_counter(c.RIGHT))
        parent.suspend_updating(recursive=False)
        sc = Scene(fps=FPS, frame_clock=clock)
        sc.add(parent)
        sc.timeline = Sequential(Wait(0.3))
        compare_child(sc, "stateful", pld_ir, tmp_path)

    def test_scratch_stays_out_of_the_package(pld_ir):
        """A detached Dot helps find x; no node or resource from it crosses compiles."""
        wires = []
        for name in ("scratch", "direct"):
            sc, _ = _scene(name, {"frame_clock": "manim"})
            samples = bake.record(sc)
            other, _ = _scene(name, {"frame_clock": "manim"})
            bake.provide(other, samples)
            wires.append(other.to_wire())
        assert wires[0] == wires[1]

    @pytest.mark.parametrize("i", [0, 1, 10, 11, 12, 13, 14, 15])
    def test_back_to_back_holds_do_not_run_the_original(i, pld_ir, tmp_path):
        """At P2's former 148–540 px misses, compare on the release's actual frame, not a shifted clock."""
        from . import release_grid

        rp = release_grid.grid()
        case = rp.cases("release_parity_back_to_back")[i]
        sc, _ = release_grid.build_scene(rp, case)
        samples = bake.record(sc)
        sc, _ = release_grid.build_scene(rp, case)
        bake.provide(sc, samples)
        ev = golden.Evaluated(pld_ir, sc, tmp_path)
        rows = rp.rows(case)
        assert len(ev.frames) == len(rows) + 1
        key = "w" if case["write"] == "argument" else "x"
        for f, r in enumerate(rows):
            for k, want in ((key, r.value), ("y", r.y_x)):
                x = ev.points(k, f)[:, 0]
                assert abs((min(x) + max(x)) / 2 - want) * 135 < 1e-6

    @pytest.mark.parametrize("name", CASES)
    @pytest.mark.parametrize("clock", [{}, {"frame_clock": "manim"}], ids=["default", "manim"])
    def test_release_values(pld_ir, tmp_path, name, clock):
        s, _ = _scene(name, clock)
        samples = bake.record(s)
        s, watched = _scene(name, clock)
        bake.provide(s, samples)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        for k, want in json.loads(VALUES.read_text())[name].items():
            if not clock and name in ("fade_out", "detach", "detach_offset"):
                # CE's static wait counts int(0.3 / 0.1) = 2. The default
                # clock's 3 frames show one more copy of that frozen frame.
                want.append(want[-1])
            assert len(ev.frames) == len(want) + 1  # package endpoint isn't rendered
            for f, row in enumerate(want):
                got = _state(ev, [(watched[k], k)], f)
                if row is None:
                    assert not got[-1]
                else:
                    np.testing.assert_allclose(got, row, rtol=0, atol=1e-6, err_msg=f"{k} in {name} at {f}")
