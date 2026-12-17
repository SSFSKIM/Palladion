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


def _actors(p, c, name, offset=0):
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
        # A Dot's bounding-box centre can lose one ulp. Use a binary
        # grid for the wire identity check only, not the CE comparisons.
        if name.startswith("wire_"):
            x = round(x * 8) / 8
        m.set_x(x if name == "wire_direct" else p.Dot(c.RIGHT * x).get_x())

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
    if name in ("scratch", "wire_scratch", "wire_direct", "mixture"):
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
        change = (g if name == "group_hold" else a).animate(run_time=0.5).shift((2 + offset) * c.RIGHT)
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
    from palladion.animation.updaters import UpdaterRefused
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.theme import constants as c
    from palladion.timeline import Scene, Sequential, Wait

    from . import golden
    from .test_bake_parity import _state

    def _handoff(samples):
        """Use data only between the two scenes, as in the fresh-process probe.

        In particular, NumPy float64 has a buffer: marshal silently turns
        it into bytes rather than the number the other build expects.
        """
        import marshal

        raw = ([tuple(vars(t).values()) for t in samples.tracks],
               [tuple(vars(v).values()) for v in samples.served])
        tracks, served = marshal.loads(marshal.dumps(raw))
        return bake.Samples(tuple(bake.Track(*t) for t in tracks), tuple(bake.Served(*v) for v in served))


    def _scene(name, clock, offset=0):
        actors, watched, change, push = _actors(p, c, name, offset)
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
        if sc.frame_clock == "exact":
            # The advancing step at the first window's end still runs.
            # Neither later waits nor a resume make an extra step.
            want = {"line": [0., .1, .2], "item": [0., .1, .2],
                    "line_resume": [0., 0., 0., .1], "item_resume": [0., .1, .2, .2, .2, .3],
                    "stateful": [1 / 32, .1 + 3 / 32, .2 + 6 / 32]}[name]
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
        for name in ("wire_scratch", "wire_direct"):
            sc, _ = _scene(name, {"frame_clock": "manim"})
            with bake.forced(sc):
                samples = bake.record(sc)
            other, _ = _scene(name, {"frame_clock": "manim"})
            with bake.forced(other):
                bake.provide(other, samples)
                wires.append(other.to_wire())
        assert wires[0] == wires[1]

    @pytest.mark.parametrize("name", CASES)
    def test_release_values(pld_ir, tmp_path, name):
        clock = {"frame_clock": "manim"}
        s, _ = _scene(name, clock)
        samples = bake.record(s)
        s, watched = _scene(name, clock)
        bake.provide(s, _handoff(samples))
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        for k, want in json.loads(VALUES.read_text())[name].items():
            assert len(ev.frames) == len(want) + 1  # package endpoint isn't rendered
            for f, row in enumerate(want):
                got = _state(ev, [(watched[k], k)], f)
                if row is None:
                    assert not got[-1]
                else:
                    np.testing.assert_allclose(got, row, rtol=0, atol=1e-6, err_msg=f"{k} in {name} at {f}")


    @pytest.mark.parametrize("name", CASES)
    def test_exact_uses_its_runs_instead_of_play_and_copy_calls(pld_ir, tmp_path, name):
        s, _ = _scene(name, {})
        if name in ("write", "skip", "scratch", "read"):
            # No release row proves a first_frame read at the shift's begin.
            with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
                bake.record(s)
            return
        if name not in ("group", "detach", "detach_offset"):
            with pytest.raises(UpdaterRefused, match="suspends it within its window"):
                bake.record(s)
            return
        samples = bake.record(s)
        s, _ = _scene(name, {})
        bake.provide(s, _handoff(samples))
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        if name == "group":
            xs = {"b": [k / FPS for k in range(8)], "d": [k / FPS for k in range(8)]}
        else:
            # One zero call then four advances, all before the shift
            # begins. With _rate even the shift's first frame moves a.
            before = [.25, .60, .95, 1.30]
            rate = _rate if name == "detach_offset" else p.smooth
            xs = {"a": before + [1.65 + 2 * rate(k / 5) for k in range(5)] + [3.65] * 3,
                  "b": before + [1.65] * 8}
        for key, values in xs.items():
            assert len(ev.frames) == len(values) + 1
            for k, x in enumerate(values):
                pts = ev.points(key, k)[:, 0]
                assert (min(pts) + max(pts)) / 2 == pytest.approx(x, abs=1e-9)


    # CE 0.20.1 at 10 fps. The grouped pair moves beside an unrelated
    # Create, which is evaluated normally, not by a Python value adapter.
    FADES = {
        "plain": ([-1, -.875, -.875, -.875, -.875], [1] * 5),
        "shift": ([-3, -2.475, -2.075, -1.675, -1.275, -1, -.875, -.75],
                  [-1, -.6, -.2, .2, .6, 1, 1, 1]),
        "member": ([-3, -2.475, -1.95, -1.425, -.9, -.5, -.375, -.25],
                   [-1, -.6, -.2, .2, .6, 1, 1, 1]),
    }


    def _group_scene(name, clock, lead=False, owned=False):
        a, b, d = p.Dot(c.LEFT, key="a"), p.Dot(c.RIGHT, key="b"), p.Dot(2 * c.DOWN, key="d")
        g = golden.Owned(a, b) if owned else p.VGroup(a, b)

        def step(m, dt):
            if dt > 0:
                m.shift(.125 * c.RIGHT)

        if name == "member":
            a.add_updater(step)
        else:
            def push(m, dt):
                step(a, dt)
            d.add_updater(push)
        entering = name in ("shift", "member")
        scene = Scene(fps=10, frame_clock=clock)
        scene.add(d)
        if not entering:
            scene.add(g)
        options = {}
        if entering or name == "shift_scale":
            options["shift"] = c.RIGHT * 2
        if "scale" in name:
            options["scale"] = .5
        fade = (p.FadeIn if entering else p.FadeOut)(g, run_time=.5, rate_func=p.linear, **options)
        create = p.Create(p.Line(c.ORIGIN, c.UP), run_time=.5)
        scene.timeline = Sequential(create, fade, Wait(.3)) if lead else Sequential(p.Parallel(fade, create), Wait(.3))
        return scene


    @pytest.mark.parametrize("name,clock", [(k, "manim") for k in FADES] + [("plain", "exact"), ("member", "exact")])
    def test_group_fades_before_the_external_step_and_after_its_own_copies(name, clock, pld_ir, tmp_path):
        _compare_group(name, clock, False, pld_ir, tmp_path)


    @pytest.mark.parametrize("name", ["scale", "shift_scale"])
    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_scaled_remover_refuses_the_bake_before_it_publishes(name, clock, pld_ir):
        from palladion.ir.diagnostics import DiagnosticError

        with pytest.raises(DiagnosticError, match="BAKE_UPDATER_BESIDE_MORPH"):
            bake.record(_group_scene(name, clock))


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_an_owned_member_inherits_the_shift_exactly_once(clock, pld_ir, tmp_path):
        # The same release VGroup, represented by a rigid parent node.
        _compare_group("member", clock, True, pld_ir, tmp_path)


    def _compare_group(name, clock, owned, pld_ir, tmp_path):
        scene = _group_scene(name, clock, owned=owned)
        if name == "member" and clock == "exact":
            with bake.forced(scene), pytest.raises(UpdaterRefused, match="suspends it within its window"):
                bake.record(scene)
            return
        with bake.forced(scene):
            samples = bake.record(scene)
        scene = _group_scene(name, clock, owned=owned)
        with bake.forced(scene):
            bake.provide(scene, _handoff(samples))
            ev = golden.Evaluated(pld_ir, scene, tmp_path)
        assert len(ev.frames) == 9
        for key, xs in zip(("a", "b"), FADES[name], strict=True):
            for k, x in enumerate(xs):
                pts = ev.points(key, k)
                assert ev.visible(key, k)
                assert (min(pts[:, 0]) + max(pts[:, 0])) / 2 == pytest.approx(x)
                assert np.ptp(pts[:, 0]) == pytest.approx(.16)
                alpha = min(k / 5, 1) if len(xs) > 5 else 1 - k / 5
                assert ev.style(key, k)[3] == pytest.approx(alpha)
            assert not any(ev.visible(key, k) for k in range(len(xs), 8))


    @pytest.mark.parametrize("form,clock", [("member", "manim"), ("plain", "manim"), ("plain", "exact")])
    def test_the_package_checks_the_published_channel_not_the_private_copies(form, clock, pld_ir, tmp_path):
        from dataclasses import replace
        from palladion.ir.diagnostics import DiagnosticError

        scene = _group_scene(form, clock)
        with bake.forced(scene):
            samples = bake.record(scene)
        positions = [v for v in samples.served if v.prop == "translation"]
        assert [v.at for v in positions] == list(range(5))
        # Tamper after recording, before the other compile: its built
        # package has to be checked against the independent log.
        track, = samples.tracks
        bad = (*track.values[:2], (42., 0., 0.), *track.values[3:])
        scene = _group_scene(form, clock)
        with bake.forced(scene):
            bake.provide(scene, replace(samples, tracks=(replace(track, values=bad),)))
            with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
                golden.Evaluated(pld_ir, scene, tmp_path)


    def test_the_package_checks_a_shift_read_even_without_a_baked_writer(pld_ir, tmp_path):
        from palladion.ir.diagnostics import DiagnosticError

        options = {"frame_clock": "manim"}
        scene, _ = _scene("read", options)
        with bake.forced(scene):
            samples = bake.record(scene)
        found = [v for v in samples.served if v.prop == "translation" and v.key == "Dot['a']"]
        assert {v.at for v in found} >= set(range(8))
        scene, _ = _scene("read", options, offset=1)
        with bake.forced(scene):
            bake.provide(scene, samples)
            with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
                golden.Evaluated(pld_ir, scene, tmp_path)


    # CE 0.20.1, 10 fps, release_boundaries.py with updater_calls.py's
    # draw stub (2026-12-16-p1-c3-v13-admission ledger). Centers and fill
    # opacity of the updated dot on every drawn frame, including dt=0.
    # The release's 0.3 s smooth vertical shift is sampled at 0, 1/3, 2/3.
    _UP = (0., .1542408763401822, .8457591236598181)
    _FRAMES = {
        "branch": ([0.] * 6 + [.1, .2, .3, .4, .4, .5, .6], [0.] * 13, [1.] * 13),
        "shade": ([0.] * 3, _UP, [.5] * 3),
        "partial": ([0.] * 3, _UP, [.5] * 3),
        "nudge": ([.1, .2, .3], _UP, [1.] * 3),
        "fade": ([0.] * 2 + [1.] * 12, [0.] * 14,
                 [1., 1., 0., .011446579538697649, .041285659785796076, .11403653008945565,
                  .26580657804886093, .5, .7341934219511393, .8859634699105445,
                  .9587143402142041, .9885534204613023, 1., 1.]),
        "detach": ([0., .1, .1, .1], [0., 0., 0., .5], [1.] * 4),
    }


    def _follow_of(other, m):
        m.set_y(other.get_y())


    def _formerly_refused(name):
        from functools import partial

        d, e = p.Dot(), p.Dot(c.UP if name == "branch" else c.ORIGIN)
        d.node.key, e.node.key = "d", "e"
        sc = Scene(fps=FPS, frame_clock="manim")
        if name == "branch":
            def follow(m, dt):
                if e.get_x() > .5:
                    m.shift(c.RIGHT * dt)

            d.add_updater(follow)
            timeline = Sequential(e.animate.shift(c.RIGHT), Wait(.3))
        elif name == "fade":
            e.add_updater(lambda m: d.set_x(1.))
            timeline = Sequential(Wait(.2), p.FadeIn(d), Wait(.2))
        elif name == "detach":
            def right(m, dt):
                m.shift(c.RIGHT * dt)

            d.add_updater(right)
            timeline = Sequential(Wait(.2), p.RemoveUpdater(d, right), d.animate(run_time=.2).shift(c.UP))
        else:
            def copy_y(m):
                m.set_y(e.get_y())

            d.add_updater(partial(_follow_of, e) if name == "partial" else copy_y)
            if name == "nudge":
                d.add_updater(lambda m: m.shift(c.RIGHT * .1))
            else:
                d.add_updater(lambda m: m.set_fill(opacity=.5))
            timeline = Sequential(e.animate(run_time=.3).shift(c.UP))
        sc.add(d)
        if name != "detach":
            sc.add(e)
        sc.timeline = timeline
        return sc


    @pytest.mark.parametrize("name", _FRAMES)
    def test_original_shift_read_and_boundary_cases(name, pld_ir, tmp_path):
        scene = _formerly_refused(name)
        with bake.forced(scene):
            samples = bake.record(scene)
        scene = _formerly_refused(name)
        with bake.forced(scene):
            bake.provide(scene, _handoff(samples))
            ev = golden.Evaluated(pld_ir, scene, tmp_path)
        x, y, fill = _FRAMES[name]
        assert len(ev.frames) == len(x) + 1
        for k in range(len(x)):
            assert ev.visible("d", k)
            points = ev.points("d", k)
            center = (points.min(axis=0) + points.max(axis=0)) / 2
            assert center == pytest.approx((x[k], y[k], 0.), abs=1e-9)
            assert ev.style("d", k)[3] == pytest.approx(fill[k], abs=1e-9)


    def test_merged_writes_require_execution_of_the_specific_shift(pld_ir, tmp_path):
        """Two identical shifts. Indicate puts only b outside the lifecycle."""
        from palladion.ir.diagnostics import DiagnosticError

        def make(write_b):
            a, b, z = p.Dot(key="a"), p.Dot(c.UP, key="b"), p.Dot(c.DOWN, key="z")

            def step(m, dt):
                if dt >= 0:
                    m.shift(c.RIGHT * (.01 + dt))

            a.add_updater(step)
            tl = [Wait(.2)]
            if write_b:
                b.add_updater(step)
                tl.append(p.RemoveUpdater(b, step))
            scene = Scene(fps=FPS, frame_clock="manim")
            scene.add(a, b, z)
            scene.timeline = Sequential(*tl, p.Parallel(a.animate(run_time=.3).shift(c.UP),
                                                       b.animate(run_time=.3).shift(c.UP)),
                                        p.Indicate(b, run_time=.3))
            return scene

        # CE 0.20.1, merged_writes.jsonl: control. The wait's final calls
        # at frame 2 precede both plays' begins, then each copy takes a step.
        samples = bake.record(make(False))
        scene = make(False)
        bake.provide(scene, _handoff(samples))
        ev = golden.Evaluated(pld_ir, scene, tmp_path)
        xs = [.02, .13, .15, .26, .37, .40, .51, .62]
        assert len(ev.frames) == len(xs) + 1
        for k, (x, y) in enumerate(zip(xs, [0., 0., *_UP, 1., 1., 1.], strict=True)):
            assert ev.prop("a", "translation", k)[:2] == pytest.approx((x, y), abs=1e-9)

        # In blocked the very same step now also runs on b at that join.
        with pytest.raises(DiagnosticError) as e:
            bake.record(make(True))
        assert e.value.code == "BAKE_LIVE_OBJECT_WRITE"
        assert "Dot['b'] at frame 2" in str(e.value) and "2 changes in turn" in str(e.value)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_plain_fade_snapshot_does_not_execute_a_merged_edge(clock, pld_ir):
        from palladion.ir.diagnostics import DiagnosticError

        a, b, z = p.Dot(key="a"), p.Dot(c.UP, key="b"), p.Dot(c.DOWN, key="z")

        def external(m, dt):
            if dt >= 0:
                b.shift(c.RIGHT * (.01 + dt))

        a.add_updater(external)
        scene = Scene(fps=FPS, frame_clock=clock)
        scene.add(a, b, z)
        scene.timeline = Sequential(p.Parallel(p.FadeOut(b, run_time=.3), p.Rotate(z, angle=.5, run_time=.3)),
                                    Wait(.2))
        with pytest.raises(DiagnosticError) as e:
            bake.record(scene)
        assert e.value.code == "BAKE_LIVE_OBJECT_WRITE"
        assert "Dot['b'] at frame 0" in str(e.value) and "2 changes in turn" in str(e.value)


    def test_a_parallel_shift_cannot_supply_an_indicates_copy(pld_ir):
        from palladion.animation.updaters import UpdaterRefused

        a, b = p.Dot(), p.Dot(c.UP)
        a.add_updater(lambda m, dt: m.shift(c.RIGHT * dt))
        scene = Scene(fps=FPS, frame_clock="manim")
        scene.add(a, b)
        scene.timeline = Sequential(p.Parallel(p.Indicate(a), b.animate.shift(c.RIGHT)))
        with bake.forced(scene), pytest.raises(UpdaterRefused, match="Indicate"):
            bake.record(scene)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_paint_step_ending_before_the_shift_needs_no_paint_adapter(clock, pld_ir, tmp_path):
        a = p.Dot()
        a.node.key = "a"

        def darken(m, dt):
            m.set_fill(opacity=.5)

        a.add_updater(darken)
        scene = Scene(fps=FPS, frame_clock=clock)
        scene.add(a)
        scene.timeline = Sequential(Wait(.2), p.RemoveUpdater(a, darken), a.animate(run_time=.2).shift(c.UP))
        with bake.forced(scene):
            bake.provide(scene, bake.record(scene))
            ev = golden.Evaluated(pld_ir, scene, tmp_path)
        assert len(ev.frames) == 5
        for k, y in enumerate([0., 0., 0., .5]):
            assert ev.style("a", k)[3] == pytest.approx(.5)
            assert ev.prop("a", "translation", k)[1] == pytest.approx(y)


    def _unrelated_fade(clock, scale, trailing, *, traceable=False):
        a, b = p.Dot(key="a"), p.Dot(key="b")

        def step(m, dt):
            if m.get_y() < 2:  # a real bake, not a forced version of a trace
                m.shift(c.UP * dt)

        b.add_updater((lambda m, dt: m.shift(c.UP * dt)) if traceable else step)
        scene = Scene(fps=FPS, frame_clock=clock)
        scene.add(a, b)
        tail = [p.Rotate(p.Dot(c.UP), angle=.5, run_time=.3)] if trailing else []
        scene.timeline = Sequential(a.animate(run_time=.3).shift(c.RIGHT), p.FadeOut(a, scale=scale, run_time=.3),
                                    *tail)
        return scene


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_scaled_fade_refuses_even_an_unrelated_updater(clock, pld_ir):
        from palladion.ir.diagnostics import DiagnosticError

        scene = _unrelated_fade(clock, .5, False, traceable=True)
        with bake.forced(scene), pytest.raises(DiagnosticError, match="BAKE_UPDATER_BESIDE_MORPH"):
            bake.record(scene)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    @pytest.mark.parametrize("trailing", [False, True], ids=["interleaved", "ordinary"])
    def test_an_unrelated_moved_fade_keeps_its_ordinary_clip(clock, trailing, pld_ir, tmp_path):
        samples = bake.record(_unrelated_fade(clock, 1, trailing))
        assert not any(t.live for t in samples.tracks)
        scene = _unrelated_fade(clock, 1, trailing)
        bake.provide(scene, _handoff(samples))
        ev = golden.Evaluated(pld_ir, scene, tmp_path)
        # CE 0.20.1 on the manim clock. The default clock here keeps
        # its existing extra positive step at the second play boundary.
        assert [ev.prop("b", "translation", k)[1] for k in range(6)] == pytest.approx(
            [0., .1, .2, .3, .4, .5] if clock == "exact" else [0., .1, .2, .2, .3, .4])
        for k, x in enumerate([*_UP, 1., 1., 1.]):
            pts = ev.points("a", k)[:, 0]
            assert (max(pts) + min(pts)) / 2 == pytest.approx(x, abs=1e-9)
            alpha = [1., 1., 1., 1., _UP[2], _UP[1]][k]
            assert ev.style("a", k)[3] == pytest.approx(alpha, abs=1e-9)
            assert np.ptp(pts) == pytest.approx(.16, abs=1e-9)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_create_before_the_entrance_uses_no_copy_of_the_updater(clock, pld_ir, tmp_path):
        # The entering group isn't on the scene list during Create, so its
        # release motion is the same eight samples, starting five frames later.
        scene = _group_scene("member", clock, lead=True)
        if clock == "exact":
            with bake.forced(scene), pytest.raises(UpdaterRefused, match="suspends it within its window"):
                bake.record(scene)
            return
        with bake.forced(scene):
            bake.provide(scene, bake.record(scene))
            ev = golden.Evaluated(pld_ir, scene, tmp_path)
        assert not any(ev.visible("a", k) for k in range(5))
        for k, x in enumerate(FADES["member"][0], start=5):
            pts = ev.points("a", k)[:, 0]
            assert (min(pts) + max(pts)) / 2 == pytest.approx(x, abs=1e-9)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_shorter_fade_in_a_parallel_play_keeps_the_hold_check(pld_ir, clock):
        from palladion.animation.updaters import UpdaterRefused
        from . import release_grid

        # The release keeps updating x's copies to frame 19: x=1.9.
        # Exact cuts the list span to the fade itself at 15: x=1.5.
        rp = release_grid.grid()
        case = rp.cases("release_parity_exemption")[37]
        assert case["name"] == "FadeOut top-level 1.5 s + M bare d=2 | step"
        assert rp.rows(case)[19].value == pytest.approx(1.9)
        scene, _ = release_grid.build_scene(rp, case)
        scene.frame_clock = clock
        refusal = UpdaterRefused if clock == "exact" else NotImplementedError
        with pytest.raises(refusal, match="FadeOut"):
            bake.record(scene)


    @pytest.mark.parametrize("clock", ["exact", "manim"])
    def test_a_shift_read_between_writes_cannot_fall_back_to_local_interpolation(clock, pld_ir, tmp_path):
        from palladion.ir.diagnostics import DiagnosticError

        def make(*gap):
            a, b, seen = p.Dot(key="a"), p.Dot(c.UP, key="b"), []

            def follow(m, dt):
                x = float(a.get_x())
                m.set_x(x)
                seen.append(x)

            b.add_updater(follow)
            scene = Scene(fps=FPS, frame_clock=clock)
            scene.add(a, b)
            scene.timeline = Sequential(a.animate(run_time=.3).shift(c.RIGHT), *gap,
                                        a.animate(run_time=.3).shift(c.RIGHT))
            return scene, seen

        # The first after-loop call at frame 3 is between two writes.
        # Even a local interpolation that agrees with the next frame is
        # not a value the ordinary animation evaluator agreed to serve.
        scene, _ = make()
        with bake.forced(scene), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as error:
            bake.record(scene)
        message = str(error.value)
        if clock == "exact":
            assert "frame 0" in message and "Dot['a']" in message
            scene, _ = make(Wait(1 / FPS))
            with bake.forced(scene), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
                bake.record(scene)
            return
        assert "follow" in message and "frame 3" in message and "Dot['a']" in message
        assert "Wait(1 / fps)" in message and "one frame longer" in message

        scene, seen = make(Wait(1 / FPS))
        with bake.forced(scene):
            samples = bake.record(scene)
        scene, _ = make(Wait(1 / FPS))
        with bake.forced(scene):
            bake.provide(scene, _handoff(samples))
            ev = golden.Evaluated(pld_ir, scene, tmp_path)
        # CE 0.20.1, release_boundaries.py::shift_join. Two 0.3 s
        # shifts, separated by a 0.1 s wait that adds three calls.
        assert seen == pytest.approx([*_UP, 1., 1., 1., 1., 1., 1 + _UP[1], 1 + _UP[2], 2.], abs=1e-9)
        assert len(ev.frames) == 7 + 1
        for k, x in enumerate([*_UP, 1., 1., 1 + _UP[1], 1 + _UP[2]]):
            assert ev.prop("b", "translation", k)[0] == pytest.approx(x, abs=1e-9)
