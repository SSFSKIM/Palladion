"""Shapes made of others: `Union`, `Difference`, `Intersection`, `Exclusion`, `Outset`, and rounded corners (C2).

The names and arguments of the first four are Manim's (`mobject/geometry/boolean_ops.py`). The work is the engine's
(`measure_provider().shape`, rust/palladion_vector): curves stay curves, and a result that did not hold up against the
shapes it came from is refused and not drawn. Each works on what its operands fill as they stand where it is written, whoever
holds them, and gives a new path."""

from __future__ import annotations

import math

import numpy as np

from palladion.client.vector import JOINS, Path
from palladion.ir import schema_fb as fb
from palladion.mobject import Mobject, VMobject
from palladion.mobject.membership import scene_affine
from palladion.mobject.svg import cubics
from palladion.mobject.typeset import Typeset, measure_provider
from palladion.mobject.values import fold, is_expr

from ._params import _follows

_V = fb.PathVerb


def _shown(shape) -> list:
    """`shape` and all it holds but what is hidden in it."""
    out, stack = [], [shape]
    while stack:
        m = stack.pop()
        if m is shape or getattr(m, "_visible", None) is not False:
            out.append(m)
            stack.extend(reversed(m._submobjects))
    return out


def _paths(what: str, shape) -> list[Path]:
    """What `shape` and all it holds fill, in the coordinates of the scene, a path each."""
    if not isinstance(shape, Mobject):
        raise TypeError(f"{what} is of shapes, not {shape!r}")
    out = []
    for m in _shown(shape):
        if isinstance(m, Typeset):
            raise NotImplementedError(f"{what}: the letters of {m!r} are not combined with shapes yet. To see something through "
                                      "letters, `P.Layer(picture, mask=text)`")
        if not hasattr(m, "get_subpaths"):
            if m.node is not None and not m._owns_members() and not m.submobjects:
                raise TypeError(f"{what}: {m!r} has no outline to work with")
            continue
        if m.node is None:
            continue
        if _follows(m) or np.asarray(m.points).dtype == object:
            raise NotImplementedError(f"{what}: {m!r} follows a value, and shapes are combined once, where the line stands: "
                                      "give it one that stands still, or cut a moving one with `P.Layer(shape, clip=other)` "
                                      "or `P.Cutout(shape, hole)`")
        verbs, points = [], []
        for part in m.get_subpaths():
            part = np.asarray(part, float)[:, :2]
            curves = part.reshape(-1, 4, 2)
            verbs += [_V.MoveTo, *[_V.CubicTo] * len(curves), _V.Close]
            points += [curves[0, :1], curves[:, 1:].reshape(-1, 2)]
        if verbs:
            out.append(Path(np.array(verbs, np.uint8), np.concatenate(points), bool(m.node.fill_rule == fb.FillRule.EvenOdd)))
    return out


def _one(what: str, shape) -> Path | None:
    """What `shape` fills, as one path."""
    paths = _paths(what, shape)
    if len(paths) < 2:
        return paths[0] if paths else None
    outline = measure_provider().shape("union", paths).outline
    return Path(outline.verbs, outline.points, False) if len(outline.verbs) else None


def _length(what: str, v, least: float | None = None) -> float:
    v = fold(v)
    if is_expr(v):
        raise NotImplementedError(f"{what} follows a value: a shape is made once, where the line stands. Give it a number")
    v = float(v)
    if not math.isfinite(v) or least is not None and v < least:
        raise ValueError(f"{what} is a number{'' if least is None else f' from {least:g}'}, not {v!r}")
    return v


class _Made(VMobject):
    def _draw(self, outline) -> None:
        points, breaks = cubics(outline.verbs, outline.points) if len(outline.verbs) else (np.zeros((0, 3)), ())
        self._set_points(points, breaks=breaks)


class _OfSolids:
    """What makes a shape of flat shapes, and of solids a solid (`three_d/modelled.py`)."""

    def __new__(cls, *things, **kwargs):
        if things:
            from palladion.three_d import modelled

            if modelled.solids_in(*things):
                return getattr(modelled, cls.__name__)(*things, **kwargs)
        return super().__new__(cls)


class Union(_OfSolids, _Made):
    """All that any of the shapes covers: `P.Union(a, b, c)`. `inner_radius=.1` rounds the corners where they meet, as a
    brush would, and leaves the tips sharp.

    Of solids it is one solid: `P.Union(chest, neck, head, inner_radius=.04)`. `inner_radius=` is then the hollow of the joint, a weld or
    a cast fillet when it is small and one soft mass when it is large, and colours that differ go over into each other there. It is a
    closed `Mesh` that stands where they stood; they are not changed, and need not be shown. A solid here is any closed one, a mesh, a
    part of a model or a group of them. `finest=` is the size in metres of the finest thing its mesh shows."""

    def __init__(self, *vmobjects, inner_radius: float = 0, **kwargs):
        if not vmobjects:
            raise ValueError("Union is of one shape or more")
        super().__init__(**kwargs)
        r = _length("inner_radius", inner_radius, 0)
        paths = [p for m in vmobjects for p in _paths("Union", m)]
        provider = measure_provider()
        made = provider.shape("union", paths).outline
        if r and len(made.verbs):  # grown and shrunk again: what is narrower than the radius fills up
            grown = provider.shape("outset", [Path(made.verbs, made.points, False)], distance=r).outline
            made = provider.shape("outset", [Path(grown.verbs, grown.points, False)], distance=-r).outline
        self._draw(made)


class _Pair(_Made):
    _OP = ""

    def _combine(self, shapes) -> None:
        name = type(self).__name__
        paths = [_one(name, m) for m in shapes]
        empty = Path(np.zeros(0, np.uint8), np.zeros((0, 2)), False)
        self._draw(measure_provider().shape(self._OP, [p or empty for p in paths]).outline)


class Difference(_OfSolids, _Pair):
    """What is left of `subject` where `clip`, and any shapes after it, are cut out. Of solids it is a solid, `P.Difference(block,
    P.Cylinder(.02, 1), bevel=.001)`, as with `P.Union`, and `bevel=` rounds the edges that the cut makes."""

    _OP = "difference"

    def __init__(self, subject, clip, *more, **kwargs):
        super().__init__(**kwargs)
        self._combine((subject, clip, *more))


class Intersection(_OfSolids, _Pair):
    """What all of the shapes cover. Of solids it is a solid, and `bevel=` rounds the edges where they meet, as in `P.Difference`."""

    _OP = "intersection"

    def __init__(self, *vmobjects, **kwargs):
        if len(vmobjects) < 2:
            raise ValueError("Intersection is of two shapes or more")
        super().__init__(**kwargs)
        self._combine(vmobjects)


class Exclusion(_Pair):
    """What one of the two shapes covers and not both."""

    _OP = "exclusion"

    def __init__(self, subject, clip, **kwargs):
        super().__init__(**kwargs)
        self._combine((subject, clip))


class Outset(_Made):
    """The offset path of a shape, `amount` outside its outline, or inside for a negative amount. `joints` is what the
    corners that open become: "round", "miter" or "bevel"."""

    def __init__(self, shape, amount: float, joints: str = "round", *, miter_limit: float = 4, **kwargs):
        if joints not in JOINS:
            raise ValueError(f"joints is one of {', '.join(map(repr, JOINS))}, not {joints!r}")
        super().__init__(**kwargs)
        path = _one("Outset", shape)
        if path is None:
            return
        self._draw(measure_provider().shape("outset", [path], distance=_length("an outset's amount", amount), join=joints,
                                            miter_limit=miter_limit).outline)


def round_corners(self, radius: float) -> None:
    """`VMobject.round_corners`."""
    r = _length("a radius", radius, 0)
    paths = _paths("round_corners", self) if r else []
    for part in self.get_subpaths() if r else ():
        if not self.consider_points_equals(part[0], part[-1]):
            raise ValueError(f"round_corners: {self!r} is open, and only a closed shape has its corners rounded")
    if paths:
        made = measure_provider().shape("round", paths[:1], radii=r).outline
        points, breaks = cubics(made.verbs, made.points)
        if (at := scene_affine(self)) is not None:
            A, b = at
            points = (points - np.array(b, float)) @ np.linalg.inv(A).T
        self._set_points(points, breaks=breaks)


__all__ = ["Union", "Difference", "Intersection", "Exclusion", "Outset"]
