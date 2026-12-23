"""An outline that is a sum (`LinearPath`) and a switch between drawings (`PathSwitch`), as the engine makes them of what
the core writes."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction

import numpy as np
import pytest

from palladion.core import ExprPath, LinearPath, ParametricCurve, Path, PathSwitch, Scene, StepTrail, Tracker
from palladion.core.linear import AT_REST, linear_sum, outline_columns
from palladion.core.tests.test_order_and_skew import film, pld_ir  # noqa: F401  (fixtures)
from palladion.expr import floor

SQUARE = ([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]])


def shown(n):
    n.fill_opacity, n.stroke_opacity = 1, 0
    return n


def test_the_core_and_the_engine_sum_to_the_same_bits(pld_ir, tmp_path) -> None:  # noqa: F811
    """Random terms, with zeros of both signs, ones, tiny numbers and numbers that are not finite among the values, half
    of them read from trackers: the engine's points are `linear_sum`'s."""
    rng = np.random.default_rng(3)
    s, want = Scene(fps=10), {}
    s.timeline = s.beat(1)
    for k in range(40):
        rows, terms, numbers = int(rng.integers(1, 900)), [], []
        for t in range(rng.integers(1, 4)):
            m = rng.uniform(-9, 9, (rows, rng.integers(1, 7)))
            m[rng.random(m.shape) < .15] = -0. if k % 2 else 0.
            if t:
                m = m.astype(np.float32)
            v = rng.uniform(-3, 3, (m.shape[1], 2))
            special = rng.random(v.shape) < .4
            v[special] = rng.choice([0., -0., 1., -1., 1e-300] + [np.nan, np.inf] * (k > 30), special.sum())
            numbers.append((m, v))
            values = []
            for j, (x, y) in enumerate(v):
                if j % 2 and np.isfinite([x, y]).all():
                    tr = Tracker(key=f"t{k}-{t}-{j}")
                    tr.value = (x, y)
                    s.add(tr)
                    x, y = tr.read("value", 0), tr.read("value", 1)
                values.append((x, y))
            terms.append((m, values))
        s.add(LinearPath([0] + [1] * (rows - 1), terms, key=f"p{k}"))
        want[f"p{k}"] = linear_sum(numbers, rows)
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True)
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    nodes = json.loads(run("evaluate", str(tmp_path / "s.pldn"), "--frames", "0:1").splitlines()[0])["nodes"]
    for n in json.loads(run("dump", str(tmp_path / "s.pldn")))["composition"]["nodes"]:
        if n.get("key") in want:
            got = np.array([float.fromhex(x) for x in nodes[str(n["id"])]["geometry"]["points"]])
            points = want.pop(n["key"]).reshape(-1)
            same = got.view(np.uint64) == points.view(np.uint64)
            assert np.all(same | np.isnan(got) & np.isnan(points)), n["key"]
    assert not want


def test_an_outline_under_a_map_of_the_plane() -> None:
    points = np.array([[0.1, -0.0], [3, 2], [-1, 7]])
    assert linear_sum([(outline_columns(points), np.array(AT_REST))], 3).tobytes() == points.tobytes()
    m = np.array([[2, 1], [0.5, 3]])  # the images of (1, 0) and (0, 1), a row each
    assert np.allclose(linear_sum([(outline_columns(points), m)], 3), points @ m)


def pages() -> tuple[Scene, Tracker]:
    """A tracker that runs from 0 to 3, a mark that bends a drawing, and a node of three drawings the tracker picks."""
    s = Scene(fps=10)
    s.timeline = first = s.beat(1)
    t, mark = Tracker(key="t"), Tracker(key="mark")
    s.add(t, mark)
    t.tween("value", start=(0, 0), to=(3, 0), during=first)
    mark.tween("value", start=(0, 0), to=(1, 2), during=first)
    at = (mark.read("value", 0), mark.read("value", 1))
    square = np.array(SQUARE[1], dtype=float)
    bent = LinearPath(SQUARE[0], [(outline_columns(square), AT_REST), (np.array([[0], [.5], [1], [.25]], np.float32), [at])])
    circle = ParametricCurve(lambda u: (u * at[0], u * u), (0, 1))
    n = shown(PathSwitch([Path(*SQUARE), bent, circle], key="page"))
    s.add(n)
    n.choice = 1
    n.step("choice", lambda _: 1 + floor(t.read("value", 0) * .999), during=first)
    return s, t


def test_a_choice_that_follows_a_value_shows_one_drawing_a_frame(film) -> None:  # noqa: F811
    s, _ = pages()
    draws = film(s)
    kinds = [draws(f)[0][1]["geometry"]["type"] for f in range(10)]
    # floor(0.2997 f) + 1: the first drawing, stored once and drawn by name; then the bent one, then the curve
    assert kinds == ["PathGeometry"] * 4 + ["InlinePath"] * 6
    points = {f: len(draws(f)[0][1]["geometry"]["value"]["points"]) for f in range(4, 10)}
    assert points[4] == points[5] == points[6] == 4 and min(points[f] for f in (7, 8, 9)) > 4
    for f in range(10):  # one frame's own wire draws the same
        assert film(s, at=Fraction(f, 10))(f) == draws(f), f


def test_what_cannot_be_is_refused_by_name() -> None:
    square = outline_columns(np.array(SQUARE[1], dtype=float))
    with pytest.raises(ValueError, match="one row for each of the path's 4 points"):
        LinearPath(SQUARE[0], [(square[:3], AT_REST)])
    with pytest.raises(ValueError, match=r"has 2 columns: give it one \(x, y\) for each"):
        LinearPath(SQUARE[0], [(square, AT_REST[:1])])
    with pytest.raises(ValueError, match="not finite"):
        LinearPath(SQUARE[0], [(square * np.inf, AT_REST)])
    with pytest.raises(ValueError, match="no term gives them"):
        LinearPath(SQUARE[0], [])
    for pieces in ([1, 1], [2, 2], [0, 3], [4]):
        with pytest.raises(ValueError, match="pieces"):
            LinearPath([0, 1, 1, 0, 1], [(np.zeros((5, 1)), [(0, 0)])], pieces=pieces)
    assert list(LinearPath([0, 1, 1, 0, 1], [(np.zeros((5, 1)), [(0, 0)])], pieces=[2, 1]).pieces) == [2, 1]
    with pytest.raises(TypeError, match="alternate 1 is a StepTrail"):
        PathSwitch([StepTrail(Tracker())])
    with pytest.raises(ValueError, match="alternate 2 has children, clips or a parent"):
        PathSwitch([Path(*SQUARE), ExprPath(*SQUARE, Path(*SQUARE))])
