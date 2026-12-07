"""Goldens for V2's path operations (C3 composite AD8), made offline with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v2_paths.py
It writes tests/parity/goldens/v2_partial.json, v2_dash.json and v2_shape_key.json, read by
cpp/curve/tests/parity_test.cpp. Every shape here is composed for the mechanism it checks.
Points are x, y interleaved (z is zero throughout and dropped).
"""

import hashlib
import json
import pathlib
import struct

import numpy as np
import svgelements as se
from manim import (
    Annulus,
    Arc,
    Circle,
    DashedVMobject,
    Line,
    Square,
    Triangle,
    VMobject,
    LEFT,
    RIGHT,
    UP,
    DOWN,
    __version__,
)
from manim.animation.transform_matching_parts import TransformMatchingShapes
from manim.mobject.svg.svg_mobject import VMobjectFromSVGPath

assert __version__ == "0.20.1", __version__
ROOT = pathlib.Path(__file__).resolve().parents[3]
GENERATOR = "tests/parity/generators/v2_paths.py"


def xy(points):
    return [float(v) for v in np.asarray(points)[:, :2].reshape(-1)]


def shapes():
    poly = VMobject().set_points_as_corners([[0, 0, 0], [2, 0, 0], [2, 1, 0], [3, 3, 0]])
    bowed = VMobject()
    bowed.points = np.array([[0, 0, 0], [3, 2, 0], [-1, 2, 0], [2, 0, 0]], dtype=float)
    two = Square(side_length=1).shift(LEFT * 2)
    two.append_points(Square(side_length=0.5).shift(RIGHT * 2).points)
    return {
        "circle": Circle(radius=1.5).shift(0.3 * RIGHT),
        "square": Square(side_length=2),
        "arc": Arc(radius=1, start_angle=0.3, angle=2.0),
        "polyline": poly,
        "line": Line(LEFT * 2, RIGHT * 2 + UP),
        "annulus": Annulus(inner_radius=0.5, outer_radius=1),
        "bowed": bowed,
        "two_squares": two,
    }


def write(name, cases):
    out = ROOT / "tests/parity/goldens" / name
    out.write_text(json.dumps({"manim": __version__, "generator": GENERATOR, "cases": cases}, indent=1) + "\n")
    print(out.relative_to(ROOT), len(cases), "cases")


def partial_cases():
    ranges = [(0, 1), (0, 0), (0, 0.37), (0.25, 0.5), (0.5, 0.5), (0.1, 0.9), (0.6, 1.0), (0.999, 1),
              (0.33, 0.34), (1, 1), (0.125, 0.875)]
    cases = []
    for name, m in shapes().items():
        for a, b in ranges:
            part = m.copy()
            part.pointwise_become_partial(m, a, b)
            cases.append({"shape": name, "points": xy(m.points), "num_curves": m.get_num_curves(),
                          "a": a, "b": b, "partial": xy(part.points)})
    return cases


def dash_cases():
    params = [(15, 0.5, 0.0, True), (5, 0.3, 0.25, True), (5, 0.5, 0.8, True), (1, 0.5, 0.0, True),
              (7, 0.6, 0.5, False), (4, 0.5, 0.9, False), (3, 1.0, 0.0, True)]
    cases = []
    s = shapes()
    for name in ("line", "polyline", "square", "circle", "arc"):
        m = s[name]
        for n, r, off, eq in params:
            d = DashedVMobject(m, num_dashes=n, dashed_ratio=r, dash_offset=off, equal_lengths=eq)
            cases.append({"shape": name, "points": xy(m.points), "closed": bool(m.is_closed()),
                          "num_dashes": n, "ratio": r, "offset": off, "equal_lengths": eq,
                          "straight": name in ("line", "polyline", "square"),
                          "dashes": [xy(p.points) for p in d.submobjects]})
    return cases


def canonical_key(points):
    """The canonical form of cpp/curve/include/palladion/curve/shape_key.h, in numpy."""
    p = np.asarray(points, dtype=float)[:, :2].copy()
    assert np.isfinite(p).all()
    if len(p):
        anchors = np.concatenate([p[0::4], p[3::4]])
        c = (anchors.min(axis=0) + anchors.max(axis=0)) / 2
        p = p + (-c)
        assert np.isfinite(p).all()  # shape_key.h: refused where the centring overflows
        h = p[:, 1].max() - p[:, 1].min()
        with np.errstate(divide="ignore", over="ignore"):
            k = np.float64(1.0) / h
        if h != 0 and np.isfinite(k):
            anchors = np.concatenate([p[0::4], p[3::4]])
            c2 = (anchors.min(axis=0) + anchors.max(axis=0)) / 2
            p = k * (p - c2) + c2
    q = np.rint(p * 1000) + 0.0
    return hashlib.sha256(q.astype("<f8").tobytes()).hexdigest(), q


def manim_rounded(m):
    """What get_mobject_key hashes, as integers (its normalisation, without the salted hash)."""
    m = m.copy()
    m.center()
    m.set(height=1)
    return np.rint(np.round(m.points, 3)[:, :2] * 1000) + 0.0


SVG = "M 0 0 L 10 0 Q 15 5 10 10 C 5 12 2 8 0 5 Z M 20 20 L 25 20 L 25 25 L 20 20.00001 Z"


def svg_case():
    path = se.Path(SVG)
    verbs, pts = [], []
    for seg in path:
        if isinstance(seg, se.Move):
            verbs.append(0); pts += [seg.end.x, seg.end.y]
        elif isinstance(seg, se.Line):
            verbs.append(1); pts += [seg.end.x, seg.end.y]
        elif isinstance(seg, se.QuadraticBezier):
            verbs.append(2); pts += [seg.control.x, seg.control.y, seg.end.x, seg.end.y]
        elif isinstance(seg, se.CubicBezier):
            verbs.append(3); pts += [seg.control1.x, seg.control1.y, seg.control2.x, seg.control2.y, seg.end.x, seg.end.y]
        elif isinstance(seg, se.Close):
            verbs.append(4)
    m = VMobjectFromSVGPath(path)
    return {"verbs": verbs, "path": [float(v) for v in pts], "manim_points": xy(m.points)}


def shape_key_cases():
    s = shapes()
    sq = Square(side_length=2)
    keyed = {
        "square": sq,
        "square_moved_scaled": sq.copy().scale(2.5).shift(3 * RIGHT + DOWN),
        "square_rotated": sq.copy().rotate(0.5),
        "square_stretched": sq.copy().stretch(2, 0),
        "circle": s["circle"],
        "triangle": Triangle(),
        "bowed": s["bowed"],
        "polyline": s["polyline"],
        "line": s["line"],
        "annulus": s["annulus"],
    }
    keys = {n: TransformMatchingShapes.get_mobject_key(m) for n, m in keyed.items()}
    cases = []
    for name, m in keyed.items():
        digest, q = canonical_key(m.points)
        assert np.array_equal(q, manim_rounded(m)), name
        same = sorted(o for o in keyed if keys[o] == keys[name])
        cases.append({"shape": name, "points": xy(m.points), "key": digest, "same_manim_key": same})
    # Zero height: Manim does not scale it (rescale_to_fit returns), nor does the key.
    flat = Line(LEFT * 2, RIGHT * 3)
    digest, q = canonical_key(flat.points)
    assert np.array_equal(q, manim_rounded(flat))
    cases.append({"shape": "horizontal_line", "points": xy(flat.points), "key": digest, "zero_height": True})
    # So flat that 1 / h overflows: Manim's points turn to NaN; the key skips the scale.
    sliver = VMobject()
    sliver.points = np.array([[0, 0, 0], [1 / 3, 1e-320 / 3, 0], [2 / 3, 2e-320 / 3, 0], [1, 1e-320, 0]])
    digest, _ = canonical_key(sliver.points)
    cases.append({"shape": "overflowing_scale", "points": xy(sliver.points), "key": digest, "zero_height": False})
    assert keys["square"] == keys["square_moved_scaled"] != keys["square_rotated"]
    return {"cases": cases, "svg": svg_case()}


if __name__ == "__main__":
    write("v2_partial.json", partial_cases())
    write("v2_dash.json", dash_cases())
    sk = shape_key_cases()
    write("v2_shape_key.json", sk["cases"] + [{"svg": sk["svg"]}])
