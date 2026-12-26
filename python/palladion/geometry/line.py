"""Lines, arrows, vectors, elbows and angles (C3 V4; AD4).

Ported from `manim/mobject/geometry/line.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md), operation for operation: a `Line` is one cubic curve with its
handles at thirds (or an `ArcBetweenPoints` when `path_arc` is not zero), shortened at
both ends by `buff` by proportion of its curves; an `Arrow` adds a tip whose length is
at most a quarter of the line's and narrows its stroke on short arrows.

Generated pieces are keyed from the parent's key (Z4): an arrow's tips `"tip"` and
`"start_tip"` (`arc.py`), an angle's dot `"dot"`. `DashedLine` is drawn dashed by the
engine (`dashed.py`).

With ends, lines or a parameter that vary (an expression path, `_params.py`), Manim's
choices of a value become `where`: a line shorter than twice its `buff` is kept whole,
an `Angle`'s radius and the way round its arc, a line put on new ends that is made
anew where its own ends meet; an arrow's tip length and stroke width are the lesser
by `np.minimum`. Where an `Angle`'s lines are parallel (Manim raises) the mark is
drawn about the first line's start, finite (an arc that may be a whole circle), its
dot at that point where the mark's centre gives it no direction. Refused: a line met at a mobject's
boundary where an end varies (`get_boundary_point` reads numbers), a `buff` on a
curved line (`path_arc`) where it or the ends vary (its partial curves are as many as
they decide), and a read of the dashes of a `DashedLine` whose ends vary (`dashed.py`):
such a line is built, and the engine counts its dashes at each instant.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import Dash
from palladion.mobject import Mobject, VGroup, VMobject
from palladion.mobject import manim_math as mm
from palladion.mobject.handle import is_view
from palladion.mobject.in_frame import goes_with
from palladion.mobject.plain_reads import for_decision
from palladion.mobject import stepping as _stepping
from palladion.mobject.stepping import CALL
from palladion.mobject.values import as_point, fold, in_plane
from palladion.paint.node import making
from palladion.theme.colors import WHITE
from palladion.theme.constants import (DEFAULT_DASH_LENGTH, DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, DEGREES, LARGE_BUFF,
                                       LEFT, MED_SMALL_BUFF, ORIGIN, RIGHT, UP)

from ._params import classified, refuse_varying
from ._space import angle_of_vector, line_intersection, norm, normalize, pick, turn, unit, varies
from .arc import Arc, ArcBetweenPoints, Dot, TipableVMobject, _choose
from .dashed import _Dashed
from .tips import ArrowTriangleFilledTip

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


def _min(a, b):
    """Python's `min`; with an expression, `np.minimum` (the lesser, the first on a tie)."""
    return np.minimum(a, b) if varies(a) or varies(b) else min(a, b)


def _points_array(points) -> np.ndarray:
    """`np.array(points)`; points that hold expressions as an object array."""
    if varies(points):
        return np.array([list(p) for p in points], dtype=object)
    return np.array(points)


def _without_key(kwargs: dict) -> dict:
    """The style keywords for a construction aid that is not itself drawn."""
    return {k: v for k, v in kwargs.items() if k != "key"}


class Line(TipableVMobject):
    """A straight path from `start` to `end` (points, or mobjects met at their boundary)."""

    @classified(
        expression=("start", "end"),
        structural={
            "buff": "whether the ends are pulled in (Manim compares the line's length with twice it)",
            "path_arc": "whether the line is straight or an arc",
        },
    )
    def __init__(self, start=LEFT, end=RIGHT, buff: float = 0, path_arc: float = 0, **kwargs) -> None:
        self.dim = 3
        self.buff = buff
        self.path_arc = path_arc
        self._set_start_and_end_attrs(start, end)
        super().__init__(**kwargs)
        goes_with(self, *(m for m in (start, end) if isinstance(m, Mobject)), both=True)

    def generate_points(self) -> None:
        self.set_points_by_ends(start=self.start, end=self.end, buff=self.buff, path_arc=self.path_arc)

    def set_points_by_ends(self, start, end, buff: float = 0, path_arc: float = 0) -> None:
        self._set_start_and_end_attrs(start, end)
        if path_arc:
            arc = ArcBetweenPoints(self.start, self.end, angle=self.path_arc)
            self.set_points(arc.points)
        else:
            self.set_points_as_corners(np.asarray([self.start, self.end]))
        self._account_for_buff(buff)

    def init_points(self) -> None:
        self.generate_points()

    def _account_for_buff(self, buff: float) -> None:
        if not varies(buff) and buff <= 0:
            return
        if self.path_arc != 0 and (varies(buff) or varies(self.start) or varies(self.end)):
            refuse_varying(type(self).__name__, f"{type(self).__name__}'s ends are pulled in by `buff` along an arc "
                           "(`path_arc`) by proportion of its curves, as many as the buff and the arc's length "
                           "decide, and here one varies: give a buff and ends that are numbers, or a straight line")
        length = self.get_length() if self.path_arc == 0 else self.get_arc_length()
        if varies(length) or varies(buff):
            # Ends or a buff that vary, on a straight line (one curve): Manim's partial
            # curve, chosen with the whole where the buff is not above 0 or the line is
            # shorter than twice it.
            a = buff / length
            whole = self._points
            part = mm.partial_bezier_points(whole, a, 1 - a)
            keep = length < 2 * buff if not varies(buff) else X.logical_or(buff <= 0.0, length < 2 * buff)
            self._set_points(_choose(keep, whole, part))
            return
        if length < 2 * buff:
            return
        buff_proportion = buff / length
        self._become_partial(self, buff_proportion, 1 - buff_proportion)

    def _set_start_and_end_attrs(self, start, end) -> None:
        # A mobject is met at its boundary in the direction of the other end.
        if not (isinstance(start, Mobject) or isinstance(end, Mobject)):  # the direction is not read
            self.start, self.end = self._pointify(start), self._pointify(end)
            return
        rough_start = self._pointify(start)
        rough_end = self._pointify(end)
        if varies(rough_start) or varies(rough_end):
            raise TypeError(f"{type(self).__name__}: an end given as a mobject is met at its boundary in the direction "
                            "of the other end (get_boundary_point), which reads the mobject's points as numbers, and "
                            "here an end varies (an expression, an expression path, a path an expression moves, or a "
                            "live view): give the ends as points (the mobject's get_center() or a corner)")
        vect = normalize(rough_end - rough_start)
        self.start = self._pointify(start, vect)
        self.end = self._pointify(end, -vect)

    def _pointify(self, mob_or_point, direction=None) -> np.ndarray:
        if isinstance(mob_or_point, Mobject):
            mob = mob_or_point
            if direction is None:
                return mob.get_center()
            return mob.get_boundary_point(direction)
        p = np.array(mob_or_point)
        return p if p.shape == (3,) else as_point(p)

    def set_path_arc(self, new_value: float) -> None:
        self.path_arc = new_value
        self.init_points()

    def put_start_and_end_on(self, start, end):
        if is_view(self):  # under `.animate` (a subclass delegating here): the view's own form
            return self._kernel_put_start_and_end_on(start, end)
        curr_start, curr_end = self.get_start_and_end()
        own = self._points
        # Whether the ends can meet is the chord's, in the path's own frame (a translation
        # that varies moves both ends alike).
        chord = [own[-1][d] - own[0][d] for d in range(3)] if len(own) else [0.0] * 3
        if varies(chord) and not self._submobjects:  # with tips, the put alone (a scale by 1 where they meet)
            # Manim's line made anew between the new ends where the current ones meet, and
            # put on them otherwise, chosen by `where` (the put is finite there too). Made
            # anew it has Manim's curves: where those are not as many as the path's, the put.
            if self.path_arc:
                anew = ArcBetweenPoints(start, end, angle=self.path_arc).points
            else:
                s, e = as_point(start), as_point(end)
                anew = np.array([list(mm.interpolate(s, e, t)) for t in np.linspace(0, 1, 4)], dtype=object)
            if len(anew) != len(own):
                return super().put_start_and_end_on(start, end)
            meet = X.eq(chord[0] * chord[0] + chord[1] * chord[1] + chord[2] * chord[2], 0.0)
            super().put_start_and_end_on(start, end)
            self._set_points(self._local_array(_choose(meet, anew, self.points)))
            return self
        if varies(curr_start) or varies(curr_end):  # a chord that is not 0, or tips: the put
            return super().put_start_and_end_on(start, end)
        if np.all(curr_start == curr_end):
            self.start = np.asarray(start)
            self.end = np.asarray(end)
            self.generate_points()
        return super().put_start_and_end_on(start, end)

    def get_vector(self) -> np.ndarray:
        return self.get_end() - self.get_start()

    def get_unit_vector(self) -> np.ndarray:
        return unit(self.get_vector())

    def get_angle(self) -> float:
        return angle_of_vector(self.get_vector())

    def get_projection(self, point) -> np.ndarray:
        start = self.get_start()
        end = self.get_end()
        unit_vect = unit(end - start)
        distance = fold(np.dot(as_point(point) - start, unit_vect))
        return start + distance * unit_vect

    def get_slope(self) -> float:
        return float(np.tan(for_decision(self.get_angle())))

    def set_angle(self, angle: float, about_point=None):
        if is_view(self):  # under `.animate` (a subclass delegating here): the view's own form
            return self._kernel_set_angle(angle, about_point)
        if about_point is None:
            about_point = self.get_start()
        self.rotate(angle - self.get_angle(), about_point=about_point)
        return self

    def set_length(self, length: float):
        scale_factor = length / self.get_length()
        return self.scale(scale_factor)


class DashedLine(_Dashed, Line):
    """A line drawn in dashes of about `dash_length`, `dashed_ratio` of it dashed: Manim's
    count, `max(2, ceil(length / dash_length · dashed_ratio))`, the length being the chord
    from its first point to its last, which Manim takes anew each time the line is built
    (so a line redrawn between moving points recounts). A line whose ends are numbers
    takes the count when it is built; one whose ends vary gives the engine its dash length
    (`Dash.dash_length`), and the engine takes the count at each instant by the same rule.
    The engine draws the dashes (`dashed.py`); the reads Manim answers from its first and
    last submobject (a dash, or a tip added later) are Manim's."""

    @classified(
        structural={"dash_length": "the dash length the engine counts the dashes by",
                    "dashed_ratio": "the dash pattern the engine draws"},
        passed=("args",),
    )
    def __init__(self, *args, dash_length: float = DEFAULT_DASH_LENGTH, dashed_ratio: float = 0.5,
                 **kwargs) -> None:
        self.dash_length = dash_length
        self.dashed_ratio = dashed_ratio
        super().__init__(*args, **kwargs)
        length = self.get_length()
        if varies(length):
            # Ends that vary: the engine counts the dashes at each instant from the chord of
            # the path before any trim (so `Create` does not recount), given the dash length.
            if not (np.isfinite(float(dash_length)) and float(dash_length) > 0):
                raise ValueError(f"DashedLine's dash_length is {dash_length}: a line whose ends vary is counted "
                                 "by a dash length above 0")
            self.node.dash = Dash(count=2, ratio=float(dashed_ratio), equal_lengths=True,
                                  dash_length=float(dash_length))  # `count` is unread with a dash length
            self.node.dash_offset = 0.0
        else:
            self._set_dash(self._calculate_num_dashes(), dashed_ratio, 0.0, True)

    def _calculate_num_dashes(self) -> int:
        """Manim's count of a line whose ends are numbers."""
        return max(2, int(np.ceil((float(self.get_length()) / self.dash_length) * self.dashed_ratio)))

    def _first(self):
        """Manim's first submobject: its first dash (None with no dashes)."""
        pieces = self.get_dash_pieces()
        return pieces[0] if pieces else None

    def _last(self):
        """Manim's last submobject: its last tip, else its last dash."""
        if self._submobjects:
            return self._submobjects[-1]
        pieces = self.get_dash_pieces()
        return pieces[-1] if pieces else None

    def get_start(self):
        first = self._first()
        return super().get_start() if first is None else first[0]

    def get_end(self):
        last = self._last()
        if last is None:
            return super().get_end()
        return last.get_end() if isinstance(last, Mobject) else last[-1]

    def get_first_handle(self) -> np.ndarray:
        return self._first()[1]

    def get_last_handle(self) -> np.ndarray:
        last = self._last()
        return last.points[2] if isinstance(last, Mobject) else last[2]


class TangentLine(Line):
    """A line of `length` tangent to `vmob` at proportion `alpha`, from a chord of `2 · d_alpha`: at one
    place. On a plot, `ax.get_tangent_line(x.value, graph)` slides along it."""

    _INSTEAD = ". The tangent of a plot that slides along it is ax.get_tangent_line(x.value, graph)"

    @classified(
        expression=("length",),
        structural={
            "alpha": "which of the path's curves the tangent is read from",
            "d_alpha": "which of the path's curves the tangent is read from",
        },
        targets=("vmob",),
    )
    def __init__(self, vmob, alpha: float, length: float = 1, d_alpha: float = 1e-6, **kwargs) -> None:
        self.length = length
        self.d_alpha = d_alpha
        da = self.d_alpha
        a1 = np.clip(alpha - da, 0, 1)
        a2 = np.clip(alpha + da, 0, 1)
        super().__init__(vmob.point_from_proportion(a1), vmob.point_from_proportion(a2), **kwargs)
        self.scale(self.length / self.get_length())


class Elbow(VMobject):
    """Two sides of a square of `width`, turned by `angle`: a right-angle mark."""

    @classified(expression=("width", "angle"))
    def __init__(self, width: float = 0.2, angle: float = 0, **kwargs) -> None:
        self.angle = angle
        super().__init__(**kwargs)
        self.set_points_as_corners(np.array([UP, UP + RIGHT, RIGHT]))
        self.scale_to_fit_width(width, about_point=ORIGIN)
        with making():
            turn(self, self.angle, about_point=ORIGIN)


class Arrow(Line):
    @classified(
        expression=("max_tip_length_to_length_ratio",),
        structural={"buff": "whether the ends are pulled in (Manim compares the line's length with twice it)"},
        passed=("args",),
        inert=("stroke_width", "max_stroke_width_to_length_ratio"),
    )
    def __init__(self, *args, stroke_width: float = 6, buff: float = MED_SMALL_BUFF,
                 max_tip_length_to_length_ratio: float = 0.25, max_stroke_width_to_length_ratio: float = 5,
                 **kwargs) -> None:
        self.max_tip_length_to_length_ratio = max_tip_length_to_length_ratio
        self.max_stroke_width_to_length_ratio = max_stroke_width_to_length_ratio
        tip_shape = kwargs.pop("tip_shape", ArrowTriangleFilledTip)
        super().__init__(*args, buff=buff, stroke_width=stroke_width, **kwargs)
        # Kept so that the stroke can narrow and widen back as the arrow is scaled.
        self.initial_stroke_width = self.stroke_width
        self.add_tip(tip_shape=tip_shape)
        self._set_stroke_width_from_length()

    def _pointify(self, mob_or_point, direction=None) -> np.ndarray:
        at = super()._pointify(mob_or_point, direction)
        return in_plane(at) if varies(at) else at  # a tip is turned in the plane of the screen

    def scale(self, factor: float, scale_tips: bool = False, **kwargs):
        """Scales the line; the tips keep their size unless `scale_tips`."""
        length = self.get_length()
        if not varies(length) and length == 0:  # a length that varies is taken as not 0
            return self
        if scale_tips:
            super().scale(factor, **kwargs)
            self._set_stroke_width_from_length()
            return self
        has_tip = self.has_tip()
        has_start_tip = self.has_start_tip()
        # Scaled by 0, the line is a point, and Manim's `add_tip` leaves its ends where they
        # are (its length is 0). Where the ends vary that length is not known to be 0, so a
        # single tip is put back here without moving the ends. A double arrow's second tip
        # finds the line's length (read to its first tip) 0 or a rounding, by its numbers,
        # and on a rounding pulls the line out to the tip's base: with ends that vary, which
        # one Manim gives has no answer when the scene is written (refused before any edit).
        k = fold(factor)
        collapsed = not varies(k) and float(k) == 0 and varies(length)
        if collapsed and has_tip and has_start_tip:
            raise NotImplementedError(
                f"{self!r}.scale(0): the ends of this double arrow vary, and whether Manim's second tip pulls the "
                "line out to its base turns on a rounding of its numbers at each instant, which has no answer when "
                "the scene is written; scale by a factor other than 0, or give the arrow numbers as its ends")
        if has_tip or has_start_tip:
            if _IN_CALL and (call := CALL.get()) is not None:  # in a baked call: named before the tips come off
                call.refuse_tip_rebuild(self)
            old_tips = self.pop_tips()
        super().scale(factor, **kwargs)
        self._set_stroke_width_from_length()
        for tip, at_start, kept in ((old_tips[0] if has_tip else None, False, has_tip),
                                    (old_tips[1] if has_start_tip else None, True, has_start_tip)):
            if not kept:
                continue
            if collapsed:
                self.position_tip(tip, at_start)
                self.assign_tip_attr(tip, at_start)
                self.add(tip)
            else:
                self.add_tip(tip=tip, at_start=at_start)
        return self

    # Animations that build a copy with the subject's own `scale` (Manim's GrowFromCenter,
    # GrowFromEdge, Indicate) ask an arrow for that copy and for each part's map to it.
    scale.scales_by_parts = True

    def _scaled_copy(self, factor, scale_tips: bool = False, **kwargs):
        """A copy edited by this arrow's own `scale`, as Manim's animations take one: the
        line scaled, its stroke set from its length, the tips kept at their size and put
        back at its ends (all of it scaled with `scale_tips`)."""
        return self.copy().scale(factor, scale_tips=scale_tips, **kwargs)

    def _scale_parts(self, copy) -> list[tuple]:
        """For each part of the arrow (the line, then its tip and its start tip), the map
        of the plane of the screen `z -> a z + c` (a, c complex; `c`'s third value the move
        along OUT) that takes its points to those of the same part of `copy`, a copy of
        it edited by `_scaled_copy` and moves: `(part, copy's part, (re a, im a), c)`. Each
        such part is one similarity of the arrow's, so the point-wise blend of the two
        (Manim's interpolation) is one at every instant: `((1 - t) + t a) z + t c`. Where
        it is not, `a` and `c` are None and only a point-wise blend draws Manim's frames: a
        double arrow scaled by 0 whose second tip pulls the point its line became out to
        that tip's base (a line that bends as it grows), a part that is a point made a
        segment. Numbers where the arrow's ends are numbers, each point checked within 1e-9
        of the arrow's size; expressions where they vary. Refused for an arrow out of the
        plane of the screen."""
        pairs = [(self, copy, lambda: self.points[0], lambda: self.points[-1],  # the line's own ends
                  lambda: copy.points[0], lambda: copy.points[-1])]
        for role in ("tip", "start_tip"):
            mine = getattr(self, role) if (self.has_tip() if role == "tip" else self.has_start_tip()) else None
            if mine is None:
                continue
            theirs = getattr(copy, role)
            pairs.append((mine, theirs, lambda m=mine: m.tip_point, lambda m=mine: m.base,
                          lambda m=theirs: m.tip_point, lambda m=theirs: m.base))
        size = _extent(self, copy)
        out = []
        for part, other, z0, z1, w0, w1 in pairs:
            for mob in (part, other):
                if not _flat(mob, size):
                    raise NotImplementedError(
                        f"{self!r}: a part of an arrow that leaves the plane of the screen is not one map of that "
                        "plane, so an animation that scales it with the arrow's own `scale` has no form here; keep "
                        "the arrow in a plane facing the screen")
            a, b = _numbers(part), _numbers(other)
            if a is not None and b is not None:  # numbers: fitted from its two farthest points
                if a.shape != b.shape:
                    out.append((part, other, None, None))
                    continue
                if len(a) == 0 or float(np.ptp(a, axis=0).max()) <= 1e-9 * size:  # a point: moved, if anything
                    z0 = z1 = w0 = w1 = None
                else:
                    far = int(np.argmax(np.abs(a - a[0]).sum(axis=1)))
                    z0, z1, w0, w1 = a[0], a[far], b[0], b[far]
            else:
                z0, z1, w0, w1 = z0(), z1(), w0(), w1()
            if z0 is None:
                re, im = 1.0, 0.0
                z0, w0 = (a[0], b[0]) if len(a) else (np.zeros(3), np.zeros(3))
            else:
                r, u = z1[0] - z0[0], z1[1] - z0[1]
                p, q = w1[0] - w0[0], w1[1] - w0[1]
                d = r * r + u * u
                re, im = (p * r + q * u) / d, (q * r - p * u) / d
            c = (w0[0] - (re * z0[0] - im * z0[1]), w0[1] - (re * z0[1] + im * z0[0]), w0[2] - z0[2])
            if not _maps(part, other, re, im, c, size):
                re = im = c = None
            out.append((part, other, None if re is None else (re, im), c))
        return out

    def get_normal_vector(self) -> np.ndarray:
        p0, p1, p2 = self.tip.get_start_anchors()[:3]
        return normalize(np.cross(p2 - p1, p1 - p0))

    def reset_normal_vector(self):
        self.normal_vector = self.get_normal_vector()
        return self

    def get_default_tip_length(self) -> float:
        max_ratio = self.max_tip_length_to_length_ratio
        return _min(self.tip_length, max_ratio * self.get_length())

    def _set_stroke_width_from_length(self):
        max_ratio = self.max_stroke_width_to_length_ratio
        self.set_stroke(width=_min(self.initial_stroke_width, max_ratio * self.get_length()), family=False)
        return self


def _numbers(mob):
    """`mob`'s own points as numbers, or None where they vary."""
    pts = mob.points
    return None if varies(pts) else np.asarray(pts, dtype=float).reshape(-1, 3)


def _extent(*mobs) -> float:
    """The size the checks below allow 1e-9 of: the span of the parts' points that are
    numbers (at least 1), and the rounding of coordinates as large as theirs."""
    span, big = 1.0, 0.0
    for m in mobs:
        for part in [m, *m.submobjects]:
            pts = _numbers(part)
            if pts is not None and len(pts):
                span = max(span, float(np.ptp(pts, axis=0).max()))
                big = max(big, float(np.abs(pts).max()))
    return span + 64 * np.finfo(float).eps * big / 1e-9


def _flat(mob, size: float) -> bool:
    """Whether `mob`'s own points lie in one plane facing the screen (one height, within
    rounding where they are numbers; one expression where they vary)."""
    pts = mob.points
    if len(pts) == 0:
        return True
    zs = list(np.asarray(pts)[:, 2])
    if not any(varies(z) for z in zs):
        return float(np.ptp(np.asarray(zs, dtype=float))) <= 1e-9 * size
    return all(z is zs[0] for z in zs)


def _maps(part, other, re, im, c, size: float) -> bool:
    """Whether `z -> a z + c` takes every point of `part` to `other`'s (taken as so where
    either's points vary: there the maps are built from the arrow's own construction)."""
    a, b = _numbers(part), _numbers(other)
    if a is None or b is None or varies((re, im, *c)):
        return True
    if a.shape != b.shape:
        return False
    re, im, (cx, cy, cz) = float(re), float(im), (float(v) for v in c)
    mapped = np.stack([re * a[:, 0] - im * a[:, 1] + cx, im * a[:, 0] + re * a[:, 1] + cy, a[:, 2] + cz], axis=1)
    return bool(np.isfinite(mapped).all()) and float(np.abs(mapped - b).max(initial=0.0)) <= 1e-9 * size


class Vector(Arrow):
    """An arrow from the origin."""

    @classified(
        expression=("direction",),
        structural={"buff": "whether the ends are pulled in (Manim compares the line's length with twice it)"},
    )
    def __init__(self, direction=RIGHT, buff: float = 0, **kwargs) -> None:
        self.buff = buff
        if len(direction) == 2:
            direction = np.hstack([direction, 0])
        super().__init__(ORIGIN, direction, buff=buff, **kwargs)

    def coordinate_label(self, integer_labels: bool = True, n_dim: int = 2, color=None, **kwargs):
        from palladion import vocabulary

        Matrix = getattr(vocabulary, "Matrix", None)
        if Matrix is None:
            raise NotImplementedError("Vector.coordinate_label is not available yet: it makes a Matrix, which "
                                      "waits for V6")
        vect = np.array(self.get_end())
        if integer_labels:
            vect = np.round(vect).astype(int)
        vect = vect[:n_dim]
        vect = vect.reshape((n_dim, 1))
        label = Matrix(vect, **kwargs)
        label.scale(LARGE_BUFF - 0.2)
        shift_dir = np.array(self.get_end())
        if shift_dir[0] >= 0:  # pointing right
            shift_dir -= label.get_left() + DEFAULT_MOBJECT_TO_MOBJECT_BUFFER * LEFT
        else:  # pointing left
            shift_dir -= label.get_right() + DEFAULT_MOBJECT_TO_MOBJECT_BUFFER * RIGHT
        label.shift(shift_dir)
        if color is not None:
            label.set_color(color)
        return label


class DoubleArrow(Arrow):
    @classified(passed=("args",))
    def __init__(self, *args, **kwargs) -> None:
        if "tip_shape_end" in kwargs:
            kwargs["tip_shape"] = kwargs.pop("tip_shape_end")
        tip_shape_start = kwargs.pop("tip_shape_start", ArrowTriangleFilledTip)
        super().__init__(*args, **kwargs)
        self.add_tip(at_start=True, tip_shape=tip_shape_start)


class Angle(VMobject):
    """The arc (or, with `elbow`, the corner) marking the angle between two lines,
    in the quadrant `quadrant` picks; `dot` adds a dot keyed `child_key("dot")`."""

    @classified(
        expression=("radius", "dot_radius", "dot_distance"),
        structural={
            "quadrant": "which of the four angles between the lines is marked",
            "other_angle": "which way round the arc goes",
            "dot": "whether it has a dot",
            "elbow": "whether it is an arc or a corner",
        },
        targets=("line1", "line2"),
        inert=("dot_color",),
    )
    def __init__(self, line1, line2, radius: float | None = None, quadrant=(1, 1), other_angle: bool = False,
                 dot: bool = False, dot_radius: float | None = None, dot_distance: float = 0.55, dot_color=WHITE,
                 elbow: bool = False, **kwargs) -> None:
        super().__init__(**kwargs)
        self.lines = (line1, line2)
        self.quadrant = quadrant
        self.dot_distance = dot_distance
        self.elbow = elbow
        inter = line_intersection([line1.get_start(), line1.get_end()], [line2.get_start(), line2.get_end()])
        if radius is None:
            if quadrant[0] == 1:
                dist_1 = np.linalg.norm(line1.get_end() - inter)
            else:
                dist_1 = np.linalg.norm(line1.get_start() - inter)
            if quadrant[1] == 1:
                dist_2 = np.linalg.norm(line2.get_end() - inter)
            else:
                dist_2 = np.linalg.norm(line2.get_start() - inter)
            radius = pick(np.minimum(dist_1, dist_2) < 0.6, (2 / 3) * np.minimum(dist_1, dist_2), 0.4)
        else:
            self.radius = radius
        # Manim's `q · r · u`, the vector last: (q · r) · u, the same products.
        anchor_angle_1 = inter + line1.get_unit_vector() * (quadrant[0] * radius)
        anchor_angle_2 = inter + line2.get_unit_vector() * (quadrant[1] * radius)
        aid = _without_key(kwargs)
        right_dot = None
        if elbow:
            anchor_middle = (inter + line1.get_unit_vector() * (quadrant[0] * radius)
                             + line2.get_unit_vector() * (quadrant[1] * radius))
            angle_mobject = Elbow(**aid)
            angle_mobject.set_points_as_corners(_points_array([anchor_angle_1, anchor_middle, anchor_angle_2]))
        else:
            angle_1 = angle_of_vector(anchor_angle_1 - inter)
            angle_2 = angle_of_vector(anchor_angle_2 - inter)
            if not other_angle:
                start_angle = angle_1
                angle_fin = pick(angle_2 > angle_1, angle_2 - angle_1, 2 * np.pi - (angle_1 - angle_2))
            else:
                start_angle = angle_1
                angle_fin = pick(angle_2 < angle_1, -angle_1 + angle_2, -2 * np.pi + (angle_2 - angle_1))
            self.angle_value = angle_fin
            angle_mobject = Arc(radius=radius, angle=self.angle_value, start_angle=start_angle, arc_center=inter,
                                **aid)
            if dot:
                if dot_radius is None:
                    dot_radius = radius / 10
                else:
                    self.dot_radius = dot_radius
                right_dot = Dot(ORIGIN, radius=dot_radius, color=dot_color, key=self.child_key("dot"))
                if varies(inter) or varies(angle_mobject.get_center()):  # no direction (Manim raises): the centre
                    dot_anchor = inter + unit(angle_mobject.get_center() - inter) * radius * dot_distance
                else:
                    dot_anchor = (inter + (angle_mobject.get_center() - inter)
                                  / np.linalg.norm(angle_mobject.get_center() - inter) * radius * dot_distance)
                right_dot.move_to(dot_anchor)
        if self.expression_points:  # the mark's own path and its placement, its structure with them
            self._T = angle_mobject._T
            self.append_vectorized_mobject(angle_mobject)
        else:
            self._set_points(angle_mobject.points)
        if right_dot is not None:  # after the points: a member keeps its place as the path's is set
            self.add(right_dot)

    def get_lines(self) -> VGroup:
        return VGroup(*self.lines)

    def get_value(self, degrees: bool = False) -> float:
        return self.angle_value / DEGREES if degrees else self.angle_value

    @staticmethod
    def from_three_points(A, B, C, **kwargs) -> Angle:
        return Angle(Line(B, A), Line(B, C), **kwargs)


class RightAngle(Angle):
    @classified(expression=("length",), targets=("line1", "line2"))
    def __init__(self, line1, line2, length: float | None = None, **kwargs) -> None:
        super().__init__(line1, line2, radius=length, elbow=True, **kwargs)


__all__ = ["Line", "DashedLine", "TangentLine", "Elbow", "Arrow", "Vector", "DoubleArrow", "Angle", "RightAngle"]
