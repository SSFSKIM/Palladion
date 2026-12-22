"""Reads of points served live where the geometry is constant (`constant_points`, C3 V3).

The read forms against the pinned release (`docs/doperpowers/ledgers/2026-12-13-p1-c3-v3-points-constant-runs/`,
`reads.py`; its `reads.json` is `constant_points_reads.json` here): each shape read through
`.live`, its world reads bound to the affine map the release ran on its points. A static
shape is the identity; a moved one (shift, rotate, scale, stretch) is the map as the node's
world transform, which is what the engine reads at each instant.
"""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.schema_fb import ExprOp as Op

RELEASE = json.loads(Path(__file__).with_name("constant_points_reads.json").read_text())


def _hexes(v) -> np.ndarray:
    return np.array([float.fromhex(x) for x in v])


def _path():
    p = P.VMobject()
    p.set_points_as_corners([[-2, 0, 0], [-1, 1, 0], [0.5, 0.5, 0]])
    p.add_cubic_bezier_curve_to([1, 2, 0], [2, -1, 0], [2.5, 0, 0])
    return p


SHAPES = {
    "Line": lambda: P.Line(P.LEFT * 1.5 + P.DOWN * 0.5, P.RIGHT * 2 + P.UP),
    "Arc": lambda: P.Arc(radius=1.3, start_angle=0.4, angle=2.1),
    "Circle": lambda: P.Circle(radius=0.9).move_to([0.5, 0.2, 0]),
    "Polygon": lambda: P.Polygon([-1, -1, 0], [2, -0.5, 0], [1, 1.5, 0], [-0.5, 1, 0]),
    "VMobject": _path,
    "NumberLine": lambda: P.NumberLine(x_range=[-3, 3, 1], length=5),
    "Arrow": lambda: P.Arrow(P.LEFT, P.RIGHT * 2 + P.UP),
}
READS = {
    "get_start": lambda m: m.get_start(),
    "get_end": lambda m: m.get_end(),
    "get_anchors": lambda m: m.get_anchors(),
    "points": lambda m: m.points,
    "points[1]": lambda m: m.points[1],
    "points[-2]": lambda m: m.points[-2],
    "get_center_of_mass": lambda m: m.get_center_of_mass(),
    **{f"point_from_proportion({a})": (lambda m, a=a: m.point_from_proportion(a)) for a in (0.0, 0.3, 0.77, 1.0)},
    "get_vertices": lambda m: m.get_vertices(),
}


class _World(X._Eval):
    """Every world read as the map `x -> A x + b` (each node built at the identity)."""

    def __init__(self, A, b):
        super().__init__()
        self.M = np.identity(4)
        self.M[:3, :3], self.M[:3, 3] = A, b

    def value(self, e, frame):
        if e.op == Op.Read:
            t = e.owner
            assert t.channel == "world" and not t.captured, t
            return np.float64(self.M[t.component % 4, t.component // 4])
        return super().value(e, frame)


def _evaluated(v, ev) -> np.ndarray:
    a = np.asarray(v, dtype=object)
    return np.array([float(ev.value(c, None)) if isinstance(c, X.Expr) else float(c) for c in a.reshape(-1)])


def _refused(case: str, read: str) -> bool:
    """The release's reads the SDK does not serve: an arrow's (its end is its tip's, and
    its tip a member), and a family-wide read of a number line (its ticks are members)."""
    shape = case.split(" ")[0]
    return shape == "Arrow" or (shape == "NumberLine" and read == "get_center_of_mass")


CASES = [(k, r) for k in RELEASE["reads"] for r in RELEASE["reads"][k] if not _refused(k, r)]
REFUSED = [(k, r) for k in RELEASE["reads"] for r in RELEASE["reads"][k] if _refused(k, r) and k.endswith("static")]
OLD_REFUSAL = "reads its points as the engine has them|reads or edits the control points"


@pytest.mark.parametrize("case, read", REFUSED, ids=[f"{k}: {r}" for k, r in REFUSED])
def test_a_read_of_a_member_or_a_family_keeps_its_refusal(case, read) -> None:
    with pytest.raises(NotImplementedError, match=OLD_REFUSAL):
        READS[read](SHAPES[case.split(" ")[0]]().live)


@pytest.mark.parametrize("case, read", CASES, ids=[f"{k}: {r}" for k, r in CASES])
def test_a_live_read_of_constant_geometry_is_the_releases_under_the_world_transform(case, read) -> None:
    shape, how = case.split(" ")
    A, b = (_hexes(v) for v in RELEASE["maps"][how])
    got = _evaluated(READS[read](SHAPES[shape]().live), _World(A.reshape(3, 3), b))
    want = _hexes(RELEASE["reads"][case][read])
    np.testing.assert_allclose(got, want, rtol=0, atol=1e-9)


def test_the_read_is_an_expression_of_the_world_transform() -> None:
    start = P.Line(P.LEFT, P.RIGHT).live.get_start()
    leaves = {(leaf.owner.channel, leaf.owner.component) for c in start if isinstance(c, X.Expr)
              for leaf in X.leaves(c) if leaf.op == Op.Read}
    assert leaves and all(ch == "world" for ch, _ in leaves)


def test_temporary_instrumentation_cannot_choose_the_live_read_implementations():
    # A fresh interpreter guarantees the wrapper is present on the very
    # first use of get_end. A second use happens after it is removed.
    import subprocess
    import sys

    program = """
import palladion as P
from palladion.geometry.arc import TipableVMobject

line = P.Line()
real = TipableVMobject.get_end
TipableVMobject.get_end = lambda self: real(self)
try:
    line.live.get_end()
except NotImplementedError:
    pass
else:
    raise AssertionError('the wrapper was treated as a proved SDK read')
finally:
    TipableVMobject.get_end = real
assert isinstance(line.live.get_end()[0], P.expr.Expr)
"""
    subprocess.run([sys.executable, "-c", program], check=True)
