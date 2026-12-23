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
    expression form), in a group, faded in held (`how`: "fade", or "shift", with
    `shift=0.5 * RIGHT`) while the tracker moves, or added before it moves ("add")."""
    from palladion import BLUE, RIGHT, Add, Arrow, FadeIn, ValueTracker, VGroup, linear
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    t = ValueTracker(-0.25)
    arrow = Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, color=BLUE,
                  stroke_width=5, tip_length=0.2, max_tip_length_to_length_ratio=0.4,
                  max_stroke_width_to_length_ratio=40, key="arr")
    g = VGroup(arrow)
    s = Scene(fps=30)
    move = t.animate(run_time=0.8, rate_func=linear).set_value(-0.5)
    if how == "add":
        s.timeline = Sequential(Add(g), Parallel(move, Wait(0.8)), Wait(0.2))
    else:
        shift = {"shift": 0.5 * RIGHT} if how == "shift" else {}
        s.timeline = Sequential(Parallel(FadeIn(g, run_time=0.8, rate_func=linear, suspend_mobject_updating=True,
                                              **shift), move), Wait(0.2))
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


def _grow_scene(moves: bool):
    """The arrow of `_arrow_scene` grown held (GrowArrow, linear) while its tracker moves (`moves`)
    or stands still."""
    from palladion import BLUE, Arrow, GrowArrow, ValueTracker, linear
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    t = ValueTracker(-0.25)
    arrow = Arrow(np.zeros(3), np.array([0.0, t.get_value(), 0.0], dtype=object), buff=0, color=BLUE,
                  stroke_width=5, tip_length=0.2, max_tip_length_to_length_ratio=0.4,
                  max_stroke_width_to_length_ratio=40, key="arr")
    s = Scene(fps=30)
    grow = GrowArrow(arrow, run_time=0.8, rate_func=linear, suspend_mobject_updating=True)
    s.timeline = Sequential(Parallel(grow, t.animate(run_time=0.8, rate_func=linear).set_value(-0.5)) if moves
                            else grow, Wait(0.2))
    return s


def test_a_grow_holds_an_arrow_whose_end_follows_whole(pld_ir, tmp_path) -> None:
    """Under a grow from nothing the arrow is held as the play starts while the value moves:
    the warp's start is taken before the grow's scale applies (captures.h), so the held points
    grow with it; each frame inside the play draws what the same grow draws while the value
    stands still, and after it the arrow shows the value as it stands."""
    frames = [6, 12, 18, 24]
    moving = _extents(pld_ir, _grow_scene(True), tmp_path, "moving", frames)
    still = _extents(pld_ir, _grow_scene(False), tmp_path, "still", frames)
    for frame, a, b in zip(frames[:3], moving, still, strict=False):
        assert set(a) == set(b) and len(a) == 2, (frame, a, b)
        for e in a:
            assert np.allclose(a[e], b[e], atol=1e-5), (frame, e, a, b)
    end = moving[3]
    assert min(box[2] for box in end.values()) == pytest.approx(-0.5, abs=1e-5)  # released: the tip at the value


def test_a_mark_faded_out_while_its_range_moves_leaves_no_later_than_its_plot_point(pld_ir, tmp_path):
    """What the moving range does to its opacity goes on under the fade, and after the mark is back."""
    import palladion as P

    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    plain, faded = P.Dot(ax.c2p(2, 2), key="plain"), P.Dot(ax.c2p(2, 2), key="faded")
    s = P.Scene(fps=30)
    s.add(plain, faded)
    s.timeline = P.Sequential(P.Parallel(view.to(1), P.FadeOut(faded)), P.Wait(.2), P.Parallel(P.Add(faded), view.to(0)))
    ev = golden.Evaluated(pld_ir, s, tmp_path, "film")
    was = [ev.prop("plain", "opacity", k)[0] for k in range(len(ev.frames))]
    now = [ev.prop("faded", "opacity", k)[0] for k in range(len(ev.frames))]
    assert was[0] == 1 and was[25] == 0
    np.testing.assert_allclose(now[:30], [a * (1 - float(P.smooth(k / 30))) for k, a in enumerate(was[:30])], atol=1e-9)
    np.testing.assert_allclose(now[37:], was[37:], atol=1e-9)
