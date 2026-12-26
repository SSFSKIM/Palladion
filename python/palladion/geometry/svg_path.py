"""A shape written as SVG path data (C2): the notation for curves that most who draw in code know by heart."""

from __future__ import annotations

import math
import re

import numpy as np

from palladion.mobject import VMobject

from ._params import classified

_TAKES = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "T": 2, "A": 7, "Z": 0}
_NUMBER = re.compile(r"[\s,]*([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)")
_FLAG = re.compile(r"[\s,]*([01])")


def _said(d: str):
    """The commands of path data with their numbers, one at a time."""
    at, command = 0, None
    while at < len(d):
        if d[at].isspace() or d[at] == ",":
            at += 1
            continue
        if d[at].upper() in _TAKES:
            command, at = d[at], at + 1
        elif command is None or command in "Zz" or not _NUMBER.match(d, at):
            raise ValueError(f"path data has {d[at:at + 12]!r} where a command (M, L, H, V, C, S, Q, T, A or Z) or its next numbers belong")
        numbers = []
        for k in range(_TAKES[command.upper()]):
            flag = command in "Aa" and k in (3, 4)  # may stand without a space: "a1 1 0 01.5.5"
            got = (_FLAG if flag else _NUMBER).match(d, at)
            if got is None:
                raise ValueError(f"path data: {command} takes {_TAKES[command.upper()]} numbers, and after {len(numbers)} comes "
                                 f"{d[at:at + 12]!r}")
            numbers.append(float(got[1]))
            at = got.end()
        yield command, numbers
        command = {"M": "L", "m": "l"}.get(command, command)  # more pairs after a move are lines


def _arc(a, radii, turn: float, large: bool, positive: bool, b) -> list:
    """The cubics of an elliptical arc from `a` to `b` (SVG 2, appendix B.2.4), an eighth of a turn at most each."""
    rx, ry = map(abs, radii)
    if not rx or not ry:
        return [((2 * a + b) / 3, (a + 2 * b) / 3, b)]
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    back = np.array([[c, s], [-s, c]])
    p = back @ (a - b) / 2 / (rx, ry)
    k = max(1.0, math.hypot(*p))  # radii too small to reach grow until they do
    p, rx, ry = p / k, rx * k, ry * k
    out = math.sqrt(max(1 / max(p @ p, 1e-300) - 1, 0)) * (1 if large == positive else -1)
    middle = out * np.array([-p[1], p[0]])
    first = math.atan2(*(p - middle)[::-1])
    sweep = (math.atan2(*(-p - middle)[::-1]) - first) % math.tau
    if not positive and sweep:
        sweep -= math.tau
    n = max(math.ceil(abs(sweep) / (math.tau / 8) - 1e-9), 1)
    h, onto = 4 / 3 * math.tan(sweep / n / 4), back.T * (rx, ry)
    middle = (a + b) / 2 + onto @ middle
    ends = [(np.array([math.cos(t), math.sin(t)]), np.array([-math.sin(t), math.cos(t)])) for t in (first + sweep * k / n for k in range(n + 1))]
    out = [tuple(middle + onto @ v for v in (p + h * u, q - h * w, q)) for (p, u), (q, w) in zip(ends, ends[1:])]
    return [*out[:-1], (*out[-1][:2], b)]


def _cubics(d: str) -> np.ndarray:
    """The control points of path data, four a curve, z 0."""
    out, here, start = [], np.zeros(2), np.zeros(2)
    last, handle, begun = "", None, False  # the command before, and the handle that S and T mirror

    def to(p, q, end) -> None:
        nonlocal here
        out.extend((here, p, q, end))
        here = end

    for command, v in _said(d):
        kind, base = command.upper(), here if command.islower() else np.zeros(2)
        if not begun and kind != "M":
            raise ValueError(f"path data begins with a move, `M x y`, not with {command}")
        points = [base + v[k:k + 2] for k in range(0, len(v), 2)] if kind in "MLCSQT" else []
        straight = None
        if kind == "M":
            here, start, begun = points[0], points[0], True
        elif kind == "Z":
            straight = start if np.abs(here - start).max() > 1e-9 else None
        elif kind in "LHV":
            straight = points[0] if points else np.array([base[0] + v[0], here[1]] if kind == "H" else [here[0], base[1] + v[0]])
        elif kind in "CS":
            first = points[0] if kind == "C" else 2 * here - handle if last in ("C", "S") else here
            handle = points[-2]
            to(first, *points[-2:])
        elif kind in "QT":
            handle = points[0] if kind == "Q" else 2 * here - handle if last in ("Q", "T") else here
            end = points[-1]
            to((here + 2 * handle) / 3, (end + 2 * handle) / 3, end)
        elif np.any((end := base + v[5:]) != here):
            for curve in _arc(here, v[:2], v[2], bool(v[3]), bool(v[4]), end):
                to(*curve)
        if straight is not None:
            to((2 * here + straight) / 3, (here + 2 * straight) / 3, straight)
        last = kind
    flat = np.reshape(out, (-1, 2)) if out else np.zeros((0, 2))
    return np.hstack([flat, np.zeros((len(flat), 1))])


class SVGPath(VMobject):
    """A shape written as SVG path data, in units of the scene and with y upwards:
    `leaf = P.SVGPath("M 0 -1 C -.9 -.3 -.6 .7 0 1.2 C .6 .7 .9 -.3 0 -1 Z", fill_color="#5a9e4b", stroke_width=0)`.
    Small letters count from the point before, as ever. A whole file of artwork is a `P.SVGMobject`."""

    @classified(inert=("d",))
    def __init__(self, d: str, **kwargs):
        if not isinstance(d, str):
            raise TypeError(f"a path is written as text, `P.SVGPath(\"M 0 0 L 1 1\")`, not {d!r}")
        self.d = d
        super().__init__(**kwargs)

    def generate_points(self) -> None:
        self.set_points(_cubics(self.d))


class VMobjectFromSVGPath(SVGPath):
    """Manim's name for a shape of a path, which may be one that `svgelements` has read."""

    @classified(inert=("path_obj", "long_lines", "should_subdivide_sharp_curves", "should_remove_null_curves"))
    def __init__(self, path_obj, long_lines: bool = False, should_subdivide_sharp_curves: bool = False,
                 should_remove_null_curves: bool = False, **kwargs):
        super().__init__(path_obj if isinstance(path_obj, str) or not hasattr(path_obj, "d") else path_obj.d(), **kwargs)


__all__ = ["SVGPath", "VMobjectFromSVGPath"]
