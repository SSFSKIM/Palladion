"""Drawings bent by marks: the curve that is drawn against the map applied to the curve itself."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.ir import schema_fb as fb
from palladion.rig.bend import TOLERANCE, Marks, bendable, cubics

V = fb.PathVerb


def on(c: np.ndarray, t: np.ndarray) -> np.ndarray:
    """Cubics (n x 4 x 2) at the parameters `t`: n x t x 2."""
    b = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t ** 2 * (1 - t), t ** 3], axis=1)
    return np.einsum("tk,nkd->ntd", b, c)


def smooth_loop(rng, n: int, size: float) -> tuple[list[int], np.ndarray]:
    """A closed curve of n cubics, smooth at every joint."""
    turn = np.sort(rng.uniform(0, 2 * np.pi, n))
    p = np.c_[np.cos(turn), np.sin(turn)] * rng.uniform(.5, 1, (n, 1)) * size
    d = (np.roll(p, -1, 0) - np.roll(p, 1, 0)) / 6
    points = [p[0]]
    for i in range(n):
        j = (i + 1) % n
        points += [p[i] + d[i], p[j] - d[j], p[j]]
    return [V.MoveTo] + [V.CubicTo] * n + [V.Close], np.array(points)


def test_a_bent_curve_is_the_curves_bend_within_a_tenth_of_a_pixel() -> None:
    rng = np.random.default_rng(11)
    t = np.linspace(0, 1, 41)
    worst, count = 0.0, []
    for _ in range(12):
        size = rng.uniform(.5, 4)
        k = rng.integers(3, 14)
        marks = Marks({f"m{i}": p for i, p in enumerate(rng.uniform(-size, size, (k, 2)))})
        verbs, points = smooth_loop(rng, int(rng.integers(4, 30)), size)
        b = bendable(verbs, points, marks)
        count.append(b.pieces.mean())
        turn = rng.uniform(0, 2 * np.pi, k)
        moves = np.c_[np.cos(turn), np.sin(turn)] * marks.spread / 4
        [(rest, _)], [(drawn, _)] = cubics(b.verbs, b.points), cubics(b.verbs, b.bent(moves))
        true = marks.bent(on(rest, t), moves).reshape(-1, len(t), 2)
        worst = max(worst, np.linalg.norm(on(drawn, t) - true, axis=-1).max())
        # Smooth joints stay smooth: the drawing turns there by no more than rounding (the ends share the map's slope).
        a, z = drawn[:, 1] - drawn[:, 0], drawn[:, 3] - drawn[:, 2]
        into, out = z, np.roll(a, -1, 0)
        cross, dot = into[:, 0] * out[:, 1] - into[:, 1] * out[:, 0], (into * out).sum(1)
        assert np.abs(np.arctan2(cross, dot)).max() < 1e-6
    assert worst < TOLERANCE
    assert np.mean(count) < 12


def test_what_the_marks_do_to_a_drawing() -> None:
    rng = np.random.default_rng(2)
    p = rng.uniform(-3, 3, (50, 2))
    three = Marks({"a": (0, 0), "b": (2, 0), "c": (0, 1)})
    assert np.allclose(three.weights(three.rest), np.eye(3), atol=1e-12)
    assert np.allclose(three.weights(p).sum(1), 1)
    m = np.array([[1.2, .3], [-.4, .9]])
    assert np.allclose(three.bent(p, three.rest @ m + [1, 2] - three.rest), p @ m + [1, 2])  # any map of the plane
    assert np.allclose(Marks({"a": (4, 5)}).bent(p, [(1, 2)]), p + [1, 2])
    line = Marks({"a": (0, 0), "b": (1, 1), "c": (3, 3)})
    assert np.allclose(line.bent(line.rest, [(0, 1), (2, 0), (0, 0)]), line.rest + [(0, 1), (2, 0), (0, 0)])
    for marks in (three, line, Marks({f"m{i}": q for i, q in enumerate(rng.uniform(-2, 2, (9, 2)))})):
        h = 1e-5
        for axis, step in enumerate(np.eye(2) * h):
            slope = (marks.weights(p + step) - marks.weights(p - step)) / (2 * h)
            assert np.allclose(marks.slopes(p)[:, axis], slope, atol=1e-6)
    square = np.array([(0, 0), (1, 0), (1, 1), (0, 1.2)])
    here, there = (Marks(dict(zip("abcd", square + at)), loose=.1) for at in ((0, 0), (100, 3)))
    assert np.allclose(here.weights(p), there.weights(p + (100, 3)), atol=1e-9)  # wherever the drawing stands
    with pytest.raises(ValueError, match="'a' and 'b' stand on one place"):
        Marks({"a": (1, 1), "b": (1, 1)})


def test_an_outline_keeps_its_shape_and_its_count_of_curves() -> None:
    """A line, a quadratic, a cubic and the line of a close, then an open part: each a curve cut into its pieces."""
    verbs = [V.MoveTo, V.LineTo, V.QuadTo, V.CubicTo, V.Close, V.MoveTo, V.LineTo]
    points = np.array([(0, 0), (4, 0), (5, 1), (4, 3), (3, 4), (1, 4), (0, 3), (6, 6), (7, 7)], dtype=float)
    b = bendable(verbs, points, Marks({"a": (0, 0), "b": (4, 2), "c": (2, 5), "d": (1, 1)}))
    assert len(b.pieces) == 5 and b.pieces.sum() == (b.verbs == V.CubicTo).sum() and b.pieces.max() > 1
    assert (b.verbs == V.Close).sum() == 1 and (b.verbs == V.MoveTo).sum() == 2
    parts = cubics(b.verbs, b.points)
    whole = np.concatenate([c for c, _ in cubics(verbs, points)])
    pieces = np.concatenate([c for c, _ in parts])
    at = 0
    for c, n in zip(whole, b.pieces):
        for j in range(n):
            t = np.linspace(j / n, (j + 1) / n, 9)
            assert np.allclose(on(pieces[at][None], np.linspace(0, 1, 9)), on(c[None], t), atol=1e-12)
            at += 1
    assert np.array_equal(b.points[0], b.points[3 * int(b.pieces[:4].sum())])  # the closed part ends on its start


def test_the_core_draws_it() -> None:
    marks = Marks({"a": (0, 0), "b": (1, 0), "c": (0, 1)})
    b = bendable([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [(0, 0), (1, 0), (1, 1), (0, 1)], marks)
    s = Scene(fps=10)
    s.timeline = s.beat(1)
    t = Tracker(key="t")
    n = b.path([(0, 0), (t.read("value", 0), t.read("value", 1)), (0, 0)], key="drawing")
    s.add(t, n)
    assert len(s.to_wire()) > 0
    assert n.terms[1][0].dtype == np.float32 and n.terms[0][0].dtype == np.float64


def test_a_loop_of_a_line_may_end_with_another_width_than_it_begins() -> None:
    from palladion.rig.bend import Bendable, widths_cut

    verbs, points = [0, 1, 1, 1, 4], [(0, 0), (1, 0), (1, 1), (0, 0)]
    assert np.allclose(widths_cut(verbs, points, [1.0, .8, .6, .2], Bendable(verbs, points, np.array([1, 2, 1]), np.zeros((4, 0)))), [1, .933333, .866667, .8, .766667, .733333, .7, .666667, .633333, .6, .466667, .333333, .2], atol=1e-5)


def test_a_strokes_widths_go_with_its_outline(pld_ir, tmp_path) -> None:  # noqa: F811
    """A line that swells along itself keeps its widths where it bends, at each of the points its curves were cut into."""
    import json
    import subprocess

    import palladion as P

    from palladion.core import Path
    from palladion.mobject.svg import SVGShape

    line = SVGShape(Path([0, 3], [(0, 2), (0, 1), (0, -1), (0, -2)]), np.array([(0, 2, 0), (0, 1, 0), (0, -1, 0), (0, -2, 0)], float), ())
    line._widths = np.array([1, .5, .25, 0], np.float32)
    line._lower_to_node()
    line.set_stroke("#222222", 10)
    assert type(line.node) is Path and np.allclose(line.node.widths, (1, .5, .25, 0))
    fig = P.Rig(joints={"root": (0, 2), "elbow": (0, 0), "end": (0, -2)}, chains={"arm": "root elbow end"}).add(line, on="arm")
    s = P.Scene(fps=4)
    s.add(fig)
    s.play(fig["elbow"].animate.set_angle(1.2), run_time=.5)
    wire = s.to_wire()
    w = line.node.widths
    assert len(w) == 1 + 3 * int(line.node.pieces.sum()) and w[0] == 1 and w[-1] == 0 and (np.diff(w) < 1e-6).all()
    (tmp_path / "s.wire").write_bytes(wire)
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "s.pldn")], check=True, capture_output=True, text=True).stdout)
    assert dump["composition"]["nodes"]


def test_a_path_has_no_columns_for_what_moves_nothing_of_it() -> None:
    import palladion as P
    from palladion.rig import Limb, Rig

    r = Rig(joints={"hips": (0, 0), "chest": (0, 2), "neck": (0, 4), "head": (0, 6)}, chains={"body": "hips chest neck head"})
    r.add(Limb(width=.6, key="coat"), P.Circle(.1, fill_opacity=1, key="button"), on="body")
    coat, button = ([m.node.terms[1] for m in r.get_family() if m.node is not None and m.node.key == k][0] for k in ("coat", "button"))
    for weights, values in (coat, button):
        assert weights.any(0).all() and 2 * weights.shape[1] == len(values)
    assert len(button[1]) < len(coat[1])


@pytest.mark.parametrize("a", [.6, 1.75, 2.4])
def test_a_long_straight_edge_of_a_thin_limb_goes_round_its_elbow(a) -> None:
    """Its bend is short against the edge: the edge is cut first where the bend begins and ends, and a stroke's widths with it."""
    from scipy.spatial import cKDTree

    from palladion.rig.bend import bendables, widths_cut
    from palladion.rig.chain import Chain

    r = .04
    chain = Chain([(0, 1.6), (0, 0), (0, -1.6)], across=r, hinges=(1,))
    assert chain.hinges == (1,)
    verbs, points = [0, 1, 1, 1, 4], np.array([(-r, 1.6), (r, 1.6), (r, -1.6), (-r, -1.6)])
    shape, = bendables([(verbs, points)], chain, moves=chain.poses())
    assert len(shape.pieces) == 4 and shape.pieces.sum() == len(shape.cuts) < 120
    go = chain.moved([(0, 1.6), (0, 0), (1.6 * np.sin(a), -1.6 * np.cos(a))])
    y = np.linspace(1.6, -1.6, 40001)
    true = np.concatenate([p + chain.weights(p) @ go for p in (np.c_[0 * y + x, y] for x in (-r, r))])
    now = shape.points + shape.weights @ go
    (c, _), = cubics(shape.verbs, now)
    side = np.repeat(np.arange(4), shape.pieces)
    off, _ = cKDTree(true).query(on(c[side % 2 == 1], np.linspace(0, 1, 9)).reshape(-1, 2))  # the two long ones
    assert off.max() < 2 * TOLERANCE
    # What a stroke's widths say of a place they say of it still.
    line = [0, 1], np.array([(r, 1.6), (r, -1.6)])
    shape, = bendables([line], chain, moves=chain.poses())
    at = shape.points[:, 1]
    assert np.allclose(widths_cut(*line, [1.0, .2], shape), .2 + .8 * (at + 1.6) / 3.2, atol=1e-5)
