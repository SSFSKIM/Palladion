"""`mob.animate.place_in(area)`: what `area.place(mob)` does at rest, as a motion.

The fit is `fitting.place`'s own, made on a copy of the object as it stands at the author's line, so
the size, the side, the area's type scale, the warnings and the refusals are the same. A motion then
takes the object there by one scale and one move, read against where the object is when it starts;
what no scale and move of the whole makes (a text on other lines, a container's items set out anew)
is refused by name."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.animate import PLACED_AGAIN
from palladion.mobject.copying import UNSEEN
from palladion.mobject.frame import add, linear_of
from palladion.mobject.membership import scene_affine, scene_linear
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import is_expr

from . import fitting
from .areas import Area
from .containers import _Container
from .ink import pieces

_NEAR = 1e-6
_MARKS = "_area_scale", "_area_fit"


class Placed:
    """Where a call takes an object: the world scale and place of the first of its nodes that stands still
    by itself (`index` in its family), and what each member then knows of its fit (`_MARKS`)."""

    def __init__(self, index: int, size: float, at, marks: list):
        self.index, self.size, self.at, self.marks = index, size, at, marks

    def settle(self, state, real) -> None:
        """Gives the script's state of the object, after the play, what a placement at rest leaves."""
        for h, marks in zip(real.get_family(), self.marks):
            now = state.state(h).__dict__
            for name in _MARKS:
                now.pop(name, None)
            now.update(marks)


def _world(h) -> tuple[float, np.ndarray] | None:
    """How long a unit along `h`'s own first axis is drawn, and where its origin is; None where either
    follows a value or it is drawn at no size."""
    node = h.node
    if any(is_expr(v) for name in ("translation", "scale", "angle", "rotation") for v in _each(node.base(name))):
        return None
    M, above = linear_of(node), scene_linear(h)
    M = np.asarray(M if above is None else above @ M)
    t, world = list(node.base("translation")), scene_affine(h)
    if world is not None:
        A, b = world
        t = [b[i] + sum(A[i, k] * t[k] for k in range(3)) for i in range(3)]
    if M.dtype == object and any(is_expr(v) for v in M.flat) or any(is_expr(v) for v in t):
        return None
    M = M.astype(float)
    size = float(np.hypot(M[0, 0], M[1, 0]))
    return (size, np.array(t, dtype=float)) if size > 0 else None


def _each(v):
    return v if isinstance(v, tuple) else (v,)


def _boxes(parts) -> list:
    out = []
    for h in parts:
        try:
            out.append(fitting._box(h))
        except (DiagnosticError, NotImplementedError, TypeError, ValueError):  # its edges follow a value: carried with the rest
            out.append(None)
    return out


def _settle(real, before: list, area, align, breaks) -> Placed:
    """Places a copy as it stands now, after the chain's calls so far, and tells the motion there."""
    token = UNSEEN.set(True)
    try:
        copy = real.copy()
    finally:
        UNSEEN.reset(token)
    # Of a container what it holds: its own box is the area's width, which nothing draws.
    family, drawn = copy.get_family(), [p for p in pieces(copy) if not isinstance(p, _Container)]
    then = _boxes(drawn)
    still = [(i, w) for i, h in enumerate(family) if h.node is not None and h._carries() and (w := _world(h)) is not None]
    for name, args, kwargs in before:
        getattr(copy, name)(*args, **kwargs)
    chained = _boxes(drawn)
    fitting.place(area, copy, align, breaks)
    if (misfit := copy.__dict__.get("_area_misfit")) is not None:
        raise fitting.misfit_error([misfit], _smaller(copy, area, misfit))
    if not still:
        raise ValueError(f"place_in({fitting.label(real)}): every part of it follows a value, so there is nothing its "
                         "size can be told by: animate the value, or place in the area what stands still")
    index, (size, at) = still[0]
    now = _boxes(drawn)
    _whole(chained, now) or _refuse(real, area)
    if (whole := _whole(then, now)) is None:
        raise NotImplementedError(f"`.animate.place_in` of {real!r} after a stretch in the same chain: write the stretch as an "
                                  "animation of its own before this one")
    k, b = whole
    return Placed(index, k * size, k * at[:2] + b, [{k: h.__dict__[k] for k in _MARKS if k in h.__dict__} for h in family])


def _smaller(copy, area, misfit) -> list:
    """What to write for a drawing that is to go there though its type is then smaller than an area sets it."""
    if misfit.needs is not None or isinstance(copy, (Typeset, _Container)):
        return []
    x0, y0, x1, y1 = fitting._kept_room(copy)
    k = copy.__dict__.get("_area_scale", 1.) * min(area.width / (x1 - x0), area.height / (y1 - y0))
    return [f"  To take it there all the same, with its type smaller: `{area._call().format(math.floor(k * 100) / 100)}`."]


def _whole(then, now) -> tuple[float, np.ndarray] | None:
    """The one scale and move that take every part from where it was to where it is; None where none does."""
    both = [(p, q) for p, q in zip(then, now) if p is not None and q is not None]
    if not both:
        return 1., np.zeros(2)
    p, q = (np.concatenate([np.min([x[i][:2] for x in both], axis=0), np.max([x[i][2:] for x in both], axis=0)]) for i in (0, 1))
    size, new = p[2:] - p[:2], q[2:] - q[:2]
    wide = int(size[1] > size[0])
    k = float(new[wide] / size[wide]) if size[wide] > 0 else 1.
    b = q[:2] - k * p[:2]
    if all(np.all(np.abs(x * k + [*b, *b] - y) <= _NEAR * max(1., np.abs(y).max())) for x, y in both):
        return k, b
    return None


def _refuse(real, area) -> None:
    what, where = fitting.label(real), area._label()
    if isinstance(real, Typeset):
        change = "ReplacementTransform" if getattr(real, "text", None) else "TransformMatchingTex"
        raise ValueError(f"place_in({what}): in {where} it stands on other lines, and type does not break again in "
                         f"motion: place a new one there and change to it, `new = area.place(...)`, "
                         f"`scene.play(P.{change}(old, new))`; or give it the same lines in both places")
    raise ValueError(f"place_in({what}): {where} sets its parts out anew, and a motion takes it whole: as it stands, "
                     "`P.Group(mob).animate.place_in(area)`; or place a new one there and change to it, `new = "
                     "area.place(...)`, `scene.play(P.ReplacementTransform(old, new))`")


def record(view, area, align, breaks) -> None:
    """`.animate.place_in(...)` on the view of an object."""
    real, chain = view._real, view._vs.builder
    if not isinstance(area, Area):
        raise TypeError(f"place_in({area!r}): an area, as `page.area(\"math\")` or `P.Area(x0, y0, x1, y1)`; to a point or "
                        "an object it is `move_to`")
    if view._vs.turning or any(m._turned for m in view._carriers()):
        raise NotImplementedError(f"`.animate.place_in` of {real!r} after a turn in the same chain: write the turn as an "
                                  "animation of its own before this one")
    again, placed = PLACED_AGAIN.get(), chain.__dict__.setdefault("_placed_in", [])
    now = again[len(placed)] if len(placed) < len(again) else _settle(real, chain._calls, area, align, breaks)
    placed.append(now)
    ref = view._vs.view(real.get_family()[now.index])
    # Where that node is as the animation starts, and then after the chain's edits before this one.
    node, held = ref._real.node, view._vs.captured
    size = X.sqrt(node.read_world(0, captured=held) ** 2 + node.read_world(1, captured=held) ** 2)
    at = [node.read_world(12 + i, captured=held) for i in range(3)]
    for op in ref._ops:
        if op[0] == "shift":
            at = [add(at[i], op[1][i]) for i in range(3)]
        else:
            L, about = op[1], op[2]
            at = [add(about[i], L[i, i] * add(at[i], -about[i])) for i in range(3)]
            size = size * X.lift(L[0, 0])
    f = X.where(X.eq(size, 0.), 1., now.size / X.where(X.eq(size, 0.), 1., size))  # as `rescale_to_fit` has it
    L = np.diag(np.array([f, f, f], dtype=object))
    for m in view._carriers():
        m._affine_own(*m._affine_in(lambda points: points, L, at))
    view.shift([add(float(now.at[i]), -at[i]) for i in range(2)] + [0.])


__all__ = ["record"]
