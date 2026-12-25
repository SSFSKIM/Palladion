"""`AnimatedBoundary`: a line that runs round the outline of an object, in one colour after another (C3; Manim's class of that name,
`manim/animation/changing.py` of Manim CE 0.20.1; MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file).

Manim draws it anew at every frame from the object as it stands. Here its lines are copies of the object's outlines that stand where
those stand, whatever moves them, and what of them is seen, how wide and in which colour is a function of the time."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.mobject import VGroup, at_line
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.typeset import Typeset
from palladion.mobject.vector import VectorFamily
from palladion.rate import smooth
from palladion.theme.colors import BLUE_B, BLUE_D, BLUE_E, GREY_BROWN
from palladion.theme.colors import color as parse_color

from ._params import classified


class AnimatedBoundary(VGroup):
    """A line that runs round the outline of `vmobject`, `cycle_rate` times a second, each time in the next of `colors`, while the one
    before it grows thin and goes.

        text = P.Text("So shiny!")
        scene.add(text, P.AnimatedBoundary(text, colors=[P.RED, P.GREEN, P.BLUE], cycle_rate=3))
        scene.wait(2)

    It begins at the line of the script it is made on, and goes with the object: where that is moved, turned and made larger the line
    is too. Its outline is the one the object has when it is made. `back_and_forth`: every other round runs back.
    `boundary_copies` are its two lines, the one that grows and the one that goes. That of some letters of a text is added as any copy
    of letters is, by `scene.play(P.Add(boundary))`."""

    @classified(structural={"cycle_rate": "which round it is in at a time"}, targets=("vmobject",),
                inert=("colors", "max_stroke_width", "back_and_forth", "draw_rate_func", "fade_rate_func", "key"))
    def __init__(self, vmobject, colors=(BLUE_D, BLUE_B, BLUE_E, GREY_BROWN), max_stroke_width: float = 3, cycle_rate: float = .5,
                 back_and_forth: bool = True, draw_rate_func=smooth, fade_rate_func=smooth, *, key: str | None = None, **style):
        if not isinstance(vmobject, (VectorFamily, Typeset)):
            raise TypeError(f"AnimatedBoundary goes round the outline of a shape or a text, not {vmobject!r}")
        colors = [parse_color(c) for c in colors]
        if not colors or not cycle_rate > 0:
            raise ValueError("AnimatedBoundary: a colour at least, and a cycle_rate that is more than 0")
        super().__init__(**style)
        self.vmobject, self.colors, self.max_stroke_width, self.cycle_rate = vmobject, colors, max_stroke_width, cycle_rate
        state = at_line.script()
        now = (X.time() if state is None or not state.plays else X.time(since=state._scene()._plays[-1].end)) * cycle_rate
        rounds = X.maximum(X.floor(now), 0.0)
        share = X.maximum(now, 0.0) - rounds
        drawn, faded = draw_rate_func(share), fade_rate_func(share)
        start, end = 0.0, drawn
        if back_and_forth:
            back = rounds - 2 * X.floor(rounds / 2) > .5
            start, end = X.where(back, 1.0 - drawn, 0.0), X.where(back, 1.0, drawn)
        which = rounds - len(colors) * X.floor(rounds / len(colors))
        self.boundary_copies = [
            _line(vmobject, (start, end), _of(colors, which), max_stroke_width),
            _line(vmobject, None, _of([colors[-1], *colors[:-1]], which), X.where(rounds < 1, 0.0, (1 - faded) * max_stroke_width))]
        for line, role in zip(self.boundary_copies, ("grows", "goes")) if key is not None else ():
            for i, node in enumerate({id(m.node): m.node for m in line.get_family() if m.node is not None}.values()):
                node.key = f"{key}.{role}.{i}"
        self.add(*self.boundary_copies)


def _of(colors: list, which) -> tuple:
    """Colour `which` of `colors`, a whole number."""
    if len(colors) == 1:
        return tuple(colors[0])
    table = X.SampledTable(0, len(colors) - 1, np.array([tuple(c)[:3] for c in colors], dtype=float))
    return tuple(X.sampled(table, which, k) for k in range(3))


def _line(of, trim: tuple | None, color: tuple, width):
    """The outlines of `of` as lines, which stand where its own stand."""
    from palladion.animation.reveal import declared

    declared(of)
    line = of.copy()
    declared(line)
    for own, copy in _nodes(of, line):
        for prop, values in _place(own, own.parent is not None and copy.parent is None).items():
            setattr(copy, prop, values[0] if len(values) == 1 else tuple(values))
    for m in line.family_members_with_points():
        for node in m._paint_nodes():
            if not hasattr(type(node), "trim_start"):
                raise NotImplementedError(f"AnimatedBoundary of {of!r}: {m!r} has no outline that a line runs along")
            node.fill_opacity, node.stroke_color, node.stroke_opacity = 0.0, color, 1.0
            node.stroke_width = width * STROKE_WIDTH_UNIT
            if trim is not None:
                node.trim_start, node.trim_end = trim
    return line


def _nodes(of, line) -> list:
    """Each node of `of`'s family, and of a text that some of it are letters of, with that of its copy."""
    out, seen = [], set()
    for a, b in zip(of.get_family(), line.get_family(), strict=True):
        for text in (a, b) if isinstance(a, Typeset) else ():
            text._typeset_frame()  # it stands about its ink's middle from the first read of where it stands
        x, y = a.node, b.node
        while x is not None and y is not None and id(y) not in seen:
            seen.add(id(y))
            out.append((x, y))
            x, y = x.parent, y.parent
    return out


def _place(node, held: bool) -> dict:
    """Where `node` stands, live; in the scene where it is `held`, stands in something its copy does not."""
    if not held:
        return {prop: [node.read(prop, k) for k in range(getattr(type(node), prop).components)]
                for prop in PLACING if hasattr(node, prop)}
    x, y = ([node.read_world(4 * j + k) for k in range(2)] for j in (0, 1))
    wide = X.maximum(X.sqrt(x[0] * x[0] + x[1] * x[1]), 1e-9)
    c, s = x[0] / wide, x[1] / wide  # its first axis; how far the second goes across that is its height, and along it its lean
    high = c * y[1] - s * y[0]
    lean = (c * y[0] + s * y[1]) / X.where(abs(high) < 1e-9, 1e-9, high)
    return {"translation": [node.read_world(12 + k) for k in range(3)], "angle": [X.arctan2(s, c)], "skew": [lean, 0.0, 0.0],
            "scale": [wide, high, wide]}


__all__ = ["AnimatedBoundary"]
