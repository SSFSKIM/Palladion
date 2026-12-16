"""Manim's fading animations against evaluation of the built package (`golden.py`)."""

from __future__ import annotations

import numpy as np
import pytest

from . import golden

CASES = golden.load("v5_fading")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def test_a_lagged_fade_refuses_a_carrier_that_paints() -> None:
    """A node that paints and carries other members cannot be faded apart from them by
    its opacity. No vocabulary mobject is one today (a path's members are not its node's
    children), so the members are stand-ins; the control is the owner's lagged fade in
    `v5_owned` (an owner that paints nothing is left out of the lag)."""
    from types import SimpleNamespace

    from ..fading import _painted

    class Painting:
        fill_opacity = stroke_opacity = 1.0

        def __init__(self, parent=None):
            self.parent = parent

    top = Painting()
    carrier, member = SimpleNamespace(node=top), SimpleNamespace(node=Painting(top))
    with pytest.raises(NotImplementedError, match="paints and also carries other members"):
        _painted([carrier, member], "FadeIn")
    owner = SimpleNamespace(node=SimpleNamespace(parent=None))
    painted = SimpleNamespace(node=Painting(owner.node))
    assert _painted([owner, painted], "FadeIn") == [painted]


# -- a fade of an arrow whose end follows a value --------------------------------------------------

def _arrow_scene(how: str):
    """An Arrow whose end follows a tracker (Manim's `always_redraw` of an Arrow, the
    expression form), in a group, faded in (`how`: "fade", or "shift", with
    `shift=0.5 * RIGHT`) while the tracker moves, or added before it moves ("add")."""
    from palladion import BLUE, RIGHT, Add, Arrow, FadeIn, ValueTracker, VGroup, linear
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    t = ValueTracker(-0.25)
    arrow = Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, color=BLUE,
                  stroke_width=5, tip_length=0.2, max_tip_length_to_length_ratio=0.4,
                  max_stroke_width_to_length_ratio=40, key="arr")
    g = VGroup(arrow)
    s = Scene(fps=30, frame_clock="manim")
    move = t.animate(run_time=0.8, rate_func=linear).set_value(-0.5)
    if how == "add":
        s.timeline = Sequential(Add(g), Parallel(move, Wait(0.8)), Wait(0.2))
    else:
        shift = {"shift": 0.5 * RIGHT} if how == "shift" else {}
        s.timeline = Sequential(Parallel(FadeIn(g, run_time=0.8, rate_func=linear, **shift), move), Wait(0.2))
    return s


def _extents(pld_ir: str, scene, tmp_path, name: str, frames) -> list[dict]:
    """At each of `frames`, `{entity: (x min, x max, y min, y max)}` of what the overlay draws."""
    import json
    import struct
    import subprocess

    def f(h):
        return struct.unpack(">f", bytes.fromhex(h[4:]))[0]

    ev = golden.Evaluated(pld_ir, scene, tmp_path, name)
    out = []
    for frame in frames:
        snap = subprocess.run([pld_ir, "snapshot", str(ev.package), "--frame", str(frame)], capture_output=True,
                              text=True, check=True)
        box = {}
        for step in json.loads(snap.stdout)["overlay"].get("steps", []):
            for d in step.get("draws", []):
                a, b, c, e, tx, ty = (f(v) for v in d["transform"]["m"][:6])  # column-major 2 x 3
                pts = [(f(p["x"]), f(p["y"])) for p in d["geometry"]["value"]["points"]]
                xs = [a * x + c * y + tx for x, y in pts]
                ys = [b * x + e * y + ty for x, y in pts]
                box[d["entity"]] = (min(xs), max(xs), min(ys), max(ys))
        out.append(box)
    return out


@pytest.mark.parametrize("how, dx", [("fade", 0.0), ("shift", -0.5)])
def test_a_fade_holds_an_arrow_whose_end_follows_whole(how, dx, pld_ir, tmp_path) -> None:
    """Manim suspends the always_redraw updater while the fade plays, so the arrow draws as
    it stood at the play's start, shaft and tip together, while the value moves on; the
    shift moves the whole of it (`-0.5 · (1 - p)`). The expression form is held the same
    way: its points (an identity warp) and its tip's place and stroke width (holds)."""
    start, = _extents(pld_ir, _arrow_scene("add"), tmp_path, "add", [0])
    got = _extents(pld_ir, _arrow_scene(how), tmp_path, how, [6, 12, 18])
    assert len(start) == 2, start
    for frame, boxes in zip((6, 12, 18), got, strict=True):
        off = dx * (1.0 - frame / 24)
        assert set(boxes) == set(start), (frame, boxes, start)
        for e, (x0, x1, y0, y1) in start.items():
            assert np.allclose(boxes[e], (x0 + off, x1 + off, y0, y1), atol=1e-5), (frame, e, boxes, start)
    shaft, tip = sorted(start.values(), key=lambda b: b[1] - b[0])
    assert abs(tip[3] - shaft[2]) < 1e-5  # the tip's base on the shaft's end


def _grow_scene(remedy: bool, moves: bool = True):
    """The arrow of `_arrow_scene` grown (GrowArrow) while its tracker moves (`moves`), or the
    form the refusal names: a copy built from `tracker.base` grown beside the move, then the
    following arrow put in its place where the play ends."""
    from palladion import BLUE, Add, Arrow, FadeOut, GrowArrow, ValueTracker, VGroup, linear
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    def arrow_to(y, key):
        return Arrow(np.zeros(3), np.array([0.0, y, 0.0], dtype=object), buff=0, color=BLUE, stroke_width=5,
                     tip_length=0.2, max_tip_length_to_length_ratio=0.4, max_stroke_width_to_length_ratio=40, key=key)

    t = ValueTracker(-0.25)
    arrow = arrow_to(t.get_value(), "arr")
    s = Scene(fps=30, frame_clock="manim")
    move = t.animate(run_time=0.8, rate_func=linear).set_value(-0.5)
    if not remedy:
        grow = GrowArrow(arrow, run_time=0.8, rate_func=linear)
        s.timeline = Sequential(Parallel(grow, move) if moves else grow, Wait(0.2))
        return s
    still = arrow_to(t.base, "still")
    s.timeline = Sequential(Parallel(GrowArrow(still, run_time=0.8, rate_func=linear), move),
                            FadeOut(still, run_time=0), Add(VGroup(arrow)), Wait(0.2))
    return s


def test_a_grow_from_nothing_of_an_arrow_whose_end_moves_is_refused_naming_a_copy() -> None:
    """A warp cannot hold points under a scale that starts at 0 (it would draw nothing), so a
    grow of an always_redraw arrow while its value moves is refused by name; the named form
    builds, and a grow while the value stands still builds as it is."""
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError) as info:
        _grow_scene(remedy=False).to_wire()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and e.file == __file__
    assert "Sequential(Parallel(GrowArrow(still), <the value's animation>), FadeOut(still, run_time=0)" in str(e)
    assert _grow_scene(remedy=True).to_wire()
    assert _grow_scene(remedy=False, moves=False).to_wire()
