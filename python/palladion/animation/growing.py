"""Manim's growing animations (C3 V5): `GrowFromPoint`, `GrowFromCenter`, `GrowFromEdge`,
`GrowArrow`, `SpinInFromNothing`.

Ported from `manim/animation/growing.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Each is an introducer whose start is the subject
shrunk to nothing at a point, in `point_color` when one is given, and which grows back
to the subject. Manim builds that start as a copy (`scale(0)`, `move_to(point)`,
`set_color(point_color)`) and interpolates from it; here those edits are recorded on
the kernel's view of the subject and run backwards (`recorded.py`), so the point is
read when the animation starts. `SpinInFromNothing` travels Manim's spiral path, a
scale by progress and a turn by `(progress - 1) · angle` about the centre, which the
recorded chain cannot hold through a scale of 0: it is written directly (`_direct.py`).
An `Arrow`'s own `scale` keeps its tips at their size: its start is the copy that `scale`
makes, put at the point, and each part grows by its own map (`_arrow.py`); a double
arrow's start, scaled by 0, is refused (Manim's differs between machines).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import PLACING
from palladion.core.nodes import _Path2D
from palladion.mobject.frame import add
from palladion.mobject.values import fold, is_expr
from palladion.mobject.lag import is_typeset, lag_index, lag_units
from palladion.mobject.form import LEANED, TILTED, UNEVEN, Form, about_out, around
from palladion.theme import constants as C
from palladion.timeline.animation import Change, moved

from . import _arrow as A
from . import _direct as D
from ._base import ScoreValue
from ._warp import captured
from .recorded import Recorded

def _each(h, lag) -> list:
    """What rises from an edge of its own: the members of a plain group or a layout, the letters of a text that is given a lag."""
    from palladion.mobject.collection import Group, VGroup

    if is_typeset(h):
        return lag_units(h) if lag else [h]
    return list(h.submobjects) if (type(h) in (Group, VGroup) or getattr(h, "LAYS_OUT", False)) and h.submobjects else [h]


_IDENTITY = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
# Manim's `STRAIGHT_PATH_THRESHOLD` (utils/paths.py): a spiral by less is a straight path.
STRAIGHT_PATH_THRESHOLD = 0.01


class GrowFromPoint(Recorded):
    """Puts `mobject` on screen and grows it from `point` (a point, or a mobject's
    centre), from `point_color` when one is given."""

    _mapped_props = PLACING  # it is drawn of the object as what that follows has it at each instant
    point = ScoreValue(vector=True)
    point_color = ScoreValue()

    def __init__(self, mobject, point, point_color=None, **kwargs):
        super().__init__(mobject, introducer=True, backwards=True, **kwargs)
        self.point, self.point_color = point, point_color
        self._translation_offset = point is None  # grow from the subject itself, not a fixed point

    def _read_handles(self) -> list:
        from palladion.mobject.handle import Mobject

        return [self.point] if isinstance(self.point, Mobject) else []

    # Manim's start is the subject's own `scale(0)` (GrowArrow's is Mobject's, with the tips).
    _OWN_SCALE = "builds its start"
    # An arrow's own `scale` (the tips kept at their size) is drawn part by part (`_arrow.py`).
    _BY_PARTS = True

    def _record(self, target) -> None:
        by_parts = bool(self._OWN_SCALE) and D.own_scale(self.mobjects[0], type(self).__name__, self._OWN_SCALE,
                                                         grows=True, by_parts=self._BY_PARTS)
        self.__dict__["_by_parts"] = by_parts
        if not by_parts:
            self._start(target)
        if self.point_color is not None:
            target._keeps_pictures = True  # as `Indicate`'s
            target.set_color(self.point_color)

    def _set_up(self) -> dict:
        super()._set_up()
        if self.__dict__["_by_parts"]:
            # Manim's start: the arrow's own `scale(0)`, then moved to the point (`move_to`:
            # the copy's box, its tips with it, centred there), read when it starts.
            arrow = self.mobjects[0]
            point = self._arrow_point(arrow)
            A.refuse_unknown(self, arrow, 0)
            start = arrow._scaled_copy(0)
            centre = start.get_center()
            return {"parts": A.parts(self, arrow, start, 0, moved=complex(centre[0], centre[1])), "point": point,
                    "depth": self._arrow_depth(arrow, point)}
        return self._more()

    def _arrow_point(self, arrow):
        """Manim's point, which the start of an arrow scaled by its own `scale` is moved to,
        as the arrow stands when the animation starts."""
        from palladion.mobject.handle import Mobject

        if isinstance(self.point, Mobject):
            raise NotImplementedError(
                f"{type(self).__name__} of {arrow!r} from {self.point!r}: the start of an arrow scaled by its own "
                "`scale` is moved to the point, and a mobject's place is read here only for the arrow's own box; "
                "give the point as numbers")
        return list(self.point)

    def _arrow_depth(self, arrow, point):
        """The move along OUT that `move_to(point)` gives the start: from the arrow's box
        centre, read when it starts, to the point's depth (a centre or an edge of the
        arrow's own box, in its plane, moves it by none)."""
        return point[2] - D.captured_point(self.target, arrow, C.ORIGIN)[2]

    def changes(self) -> list[Change]:
        out = super().changes()
        made = self._ready()
        if made and "parts" in made:  # the copy is the start: its weight is 1 - progress
            out += A.changes(self, made["parts"], lambda p, i, n: 1 - self.alpha(p, i, n), point=made["point"],
                             depth=made["depth"])
        self._moved = moved(out)
        return out

    def _check(self, compiler) -> None:
        super()._check(compiler)
        made = self._ready()
        if made and "parts" in made:
            A.check(self, compiler, made["parts"])

    def _start(self, target) -> None:
        """Manim's `create_starting_mobject`, on the chain: the subject at nothing, at the point."""
        target.scale(0)
        if self.point is not None:
            target.move_to(self.point)

    def _more(self) -> dict:
        """What a subclass sets up beside the chain."""
        return {}

class GrowFromCenter(GrowFromPoint):
    """Puts `mobject` on screen and grows it from its centre."""

    def __init__(self, mobject, point_color=None, **kwargs):
        # Manim's point is the centre, where `scale(0)` leaves the start already (an
        # arrow's own `scale` too, but for its tips, which `move_to` then centres).
        super().__init__(mobject, None, point_color, **kwargs)

    def _arrow_point(self, arrow):
        return D.captured_point(self.target, arrow, C.ORIGIN)  # the arrow's box, when it starts

    def _arrow_depth(self, arrow, point):
        return 0.0


class GrowFromEdge(GrowFromPoint):
    """Puts `mobject` on screen and grows it from the point of its box toward `edge`.

    `stretch=True` (not Manim's) has it rise from that edge at its full width, as a bar does, a solid from `P.IN`. What a
    `VGroup`, a `Group` or a layout holds then rises each from an edge of its own, one after another with a `lag_ratio`:
    `P.GrowFromEdge(towers, P.DOWN, stretch=True, lag_ratio=.1)`. A text with a lag rises letter by letter."""

    edge = ScoreValue(vector=True)

    def __init__(self, mobject, edge, point_color=None, *, stretch: bool = False, **kwargs):
        if stretch and not any(is_expr(x) or x for x in edge):
            raise ValueError("GrowFromEdge(stretch=True): the edge it rises from is a direction, P.DOWN, P.LEFT, or P.IN of a solid")
        self.edge, self.stretch = edge, stretch
        super().__init__(mobject, None, point_color, **kwargs)

    def _start(self, target) -> None:
        target.scale(0, about_edge=self.edge)  # every point at the box's critical point, as Manim's move_to puts it

    def _record(self, target) -> None:
        if not self.stretch:
            super()._record(target)
            return
        along = [d for d, x in enumerate(self.edge) if x]
        self.__dict__["_by_parts"] = False
        units = _each(self.mobjects[0], self.lag_ratio)
        if self.lag_ratio:
            vars(target)["_order"] = units
        for unit in units:
            view = target._views.view(unit)
            for d in along:
                view.stretch(0, d, about_edge=self.edge)
        if self.point_color is not None:
            target._keeps_pictures = True
            target.set_color(self.point_color)

    def changes(self) -> list[Change]:
        out = super().changes()
        if self.stretch and self.lag_ratio:  # what waits for its turn is flat, and its outline would be seen as a line
            units = vars(self.target)["_order"]
            index = lag_index(units)
            out += [Change(m.node, "stroke_opacity", lambda p, cur, i=index[id(m)]: (X.where(X.lift(self.alpha(p, i, len(units))) > 0, cur[0], 0.),))
                    for m in self.mobjects[0].family_members_with_points() if id(m) in index and isinstance(m.node, _Path2D)
                    and not any(c.prop == "stroke_opacity" and c.node is m.node for c in out)]
        return out

    def _arrow_point(self, arrow):
        return D.captured_point(self.target, arrow, self.edge)  # the arrow's box, when it starts

    def _arrow_depth(self, arrow, point):
        return 0.0


class GrowArrow(GrowFromPoint):
    """Puts `arrow` on screen and grows it from its start toward its tip, its stroke
    widening from nothing as Manim's `Arrow.scale(0, scale_tips=True)` leaves it. An arrow
    that follows a value grows from where its start is at each moment to where its end is."""

    _OWN_SCALE = None

    def __init__(self, arrow, point_color=None, **kwargs):
        super().__init__(arrow, None, point_color, **kwargs)

    def _start(self, target) -> None:
        arrow = self.mobjects[0]
        # `Arrow.scale(0, scale_tips=True, about_point=...)` is Mobject's scale of the whole
        # family (tips too), then the arrow's stroke set from its length, now 0.
        if not _moves(arrow):  # else its place is written directly (`changes`): the start moves meanwhile
            target.apply_points_function_about_point(lambda points: 0 * points, _start_of(arrow), None,
                                                     linear=np.zeros((3, 3)))
        if hasattr(arrow, "_set_stroke_width_from_length"):  # an Arrow's own stroke follows its length, now 0
            target.set_stroke(width=0, family=False)

    def _more(self) -> dict:
        arrow = self.mobjects[0]
        return {"nodes": D.placed(arrow, type(self).__name__, D.drawn(arrow, self.lag_ratio))} \
            if _moves(arrow) else {}

    def _plan(self, compiler) -> None:
        """Whether how far each part is from the arrow's start is taken as the play starts: where the arrow's
        updating is suspended, by this or by a group it is in, so that it grows as it stood then; and in a group
        where its place alone follows a value, which leaves that as it is, for a lagged group refuses a live read."""
        from palladion.timeline.composition import AnimationGroup

        groups = compiler._ancestors(self)
        self.__dict__["_held"] = any(vars(x).get("suspend_mobject_updating") for x in (self, *groups)) \
            or any(isinstance(x, AnimationGroup) for x in groups) and not _bends(self.mobjects[0])
        super()._plan(compiler)

    def changes(self) -> list[Change]:
        out = super().changes()
        nodes = self._ready().get("nodes")
        if not nodes:
            return out
        source, first = _first_point(self.mobjects[0])
        held = captured if vars(self).get("_held") else tuple
        for node, i, n, frame in nodes:
            # From the node's own place to the arrow's start, as both follow the value: the
            # parts of one arrow are drawn in the same coordinates.
            away = held([X.lift(add(add(s, -t), r)) for s, t, r in zip(
                source.base("translation"), node.base("translation"), frame.vector(_turned(source, first)), strict=True)])

            def translation(p, cur, i=i, n=n, away=away):
                a = self.alpha(p, i, n)
                return tuple(add(c, (1 - a) * d) for c, d in zip(cur, away, strict=True))

            def scale(p, cur, i=i, n=n):
                a = self.alpha(p, i, n)
                return tuple(a * c for c in cur)

            out += [Change(node, "translation", translation), Change(node, "scale", scale)]
        self._moved = moved(out)
        return out


def _moves(arrow) -> bool:
    """Whether the points or the place of a part of `arrow` follow a value."""
    return _bends(arrow) or any(is_expr(fold(c)) for m in arrow.family_members_with_points() if m.node is not None
                                for c in m.node.base("translation"))


def _bends(arrow) -> bool:
    """Whether the points of a part of `arrow` follow a value."""
    return any(is_expr(fold(c)) for m in arrow.family_members_with_points() if m.node is not None and m.expression_points
               for c in np.ravel(m._local_points(False)))


def _first_point(arrow):
    """The node of the arrow's path (of its start tip's, if it has one) and its first point there."""
    has_start_tip = getattr(arrow, "has_start_tip", None)
    src = arrow.start_tip if has_start_tip is not None and has_start_tip() else arrow
    return src.node, [fold(c) for c in src._local_points(False)[0]]


def _turned(node, p, place=(0.0, 0.0, 0.0)) -> list:
    """`place` and the vector `p` of `node`'s coordinates, as the node is turned and scaled when
    the animation starts."""
    out = []
    for row in range(3):
        acc = place[row]
        for col in range(3):
            if is_expr(p[col]) or p[col]:
                acc = node.read_world(4 * col + row, captured=True) * p[col] + acc
        out.append(acc)
    return out


def _start_of(arrow) -> list:
    """Manim's `get_start()` when the animation starts: the arrow's first point under its
    node's world transform captured then."""
    node, first = _first_point(arrow)
    return _turned(node, first, [node.read_world(12 + row, captured=True) for row in range(3)])


class SpinInFromNothing(GrowFromCenter):
    """Puts `mobject` on screen, growing it from its centre while it turns through
    `angle` (Manim's spiral path), from `point_color` when one is given."""

    _BY_PARTS = False  # a spiral of an arrow's parts by their own maps: no form here

    def __init__(self, mobject, angle: float = C.PI / 2, point_color=None, **kwargs):
        super().__init__(mobject, point_color, **kwargs)
        self.angle = angle

    def _start(self, target) -> None:
        """The start's place is written directly (`changes`); the chain keeps its colour only."""

    def _theta(self) -> float:
        return 0.0 if abs(self.angle) < STRAIGHT_PATH_THRESHOLD else float(self.angle)

    def _more(self) -> dict:
        h = self.mobjects[0]
        return {"centre": D.captured_point(self.target, h, C.ORIGIN),
                "nodes": D.placed(h, type(self).__name__, D.drawn(h, self.lag_ratio))}

    def changes(self) -> list[Change]:
        made = self._ready()
        out = Recorded.changes(self)
        theta = self._theta()
        for node, i, n, frame in made["nodes"]:
            c = frame.point(made["centre"])  # the spiral's centre where the node is drawn

            def a_of(p, i=i, n=n):
                return self.alpha(p, i, n)

            def translation(p, cur, a_of=a_of, c=c):
                a = a_of(p)
                return D.about(D.turn_matrix(C.OUT, (a - 1.0) * theta) if theta else _IDENTITY, cur, c, a)

            def angle(p, cur, a_of=a_of):
                return (cur[0] + (a_of(p) - 1.0) * theta,)

            def scale(p, cur, a_of=a_of):
                a = a_of(p)
                return tuple(a * x for x in cur)

            changes = [Change(node, "translation", translation), Change(node, "scale", scale)]
            if theta:  # a turn about the scene's OUT
                def at(p, a_of=a_of):
                    a = a_of(p)
                    A = about_out((a - 1.0) * theta, a)
                    return A, around(A, made["centre"]), (a - 1.0) * theta

                changes = Form(node, at, [*changes, Change(node, "angle", angle, from_scene=True)],
                               own=(TILTED,), above=(TILTED, UNEVEN, LEANED)).changes()
            out += changes
        self._moved = moved(out)
        return out


__all__ = ["GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing"]
