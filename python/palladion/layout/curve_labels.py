"""Labels beside the curves and points they name. Where each stands is `beside.choose`'s; what is drawn, `ink`'s.

A label's place is a number, and it stays there: a curve may be revealed, faded and restyled, and
the whole plot moved with its labels, but a curve that leaves its label stops the build. The label of
a marked point that moves goes with it (`moving_points`). Where no curve and nothing to keep clear
of follows a value, the places are found as the labels are made. Else they are found at the compile,
when it is known how far each value goes, and are kept in stores the labels read (as `columns` keeps
its places).
"""

from __future__ import annotations

import copy
import math
import numbers
import warnings
from collections.abc import Mapping

import numpy as np

from palladion.core import Equation, Text, Tracker
from palladion.expr import call_site
from palladion.geometry.arc import Dot
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.mobject.copying import in_copy
from palladion.mobject.frame import authored
from palladion.mobject.handle import Mobject, family_nodes, is_view
from palladion.mobject.in_frame import goes_with
from palladion.mobject.typeset import Typeset
from palladion.mobject.values import as_point, fold, is_expr, split_constant
from palladion.tex.matrix import KeyedGroup
from palladion.theme.constants import DL, DOWN, LEFT, RIGHT, UP, UR

from . import moving_points
from .areas import Area
from .beside import Curve, Mark, NoPlace, Point, Wish, choose, to_curve, to_mark
from .columns import _named, _numbers, _one_shift, _returns, _same, _stands
from .fitting import SMALLEST, AreaFitWarning, _box, _check_numbers, _kept_room
from .ink import Later, Reads, Unread, line_of, mark_of, pieces, reach_of
from .moving_points import together

_AT = "start", "end", "crest"
_SIDES = {tuple(v): name for v, name in ((UP, "P.UP"), (DOWN, "P.DOWN"), (LEFT, "P.LEFT"), (RIGHT, "P.RIGHT"))}
_STILL = ("Give a still plot of the shape as the curve, {ax.plot(shape): label} or P.ParametricFunction(shape, ...): "
          "it need not be in the scene")
_PLACING = "translation", "rotation", "angle", "scale", "geometry"


class CurveLabels(KeyedGroup):
    """Labels beside the curves they name, each where it reads as its own curve's.

        names = P.CurveLabels({slow: P.MathTex("k=1", color=P.BLUE),
                               fast: P.MathTex("k=4", color=P.RED)}, within=ax)
        scene.play(P.Create(slow), P.FadeIn(names[slow]))

    `labels` maps curves to labels, or is a list of `(curve, label)` pairs. A curve is a plot, a
    `ParametricFunction`, a line, an arc, any object drawn as a line. A label is any object
    made of text, equations, numbers and shapes; a number that follows a value says how far it
    goes (`value_range=`), so that its room is kept.

    `within` is the axes the curves are drawn on, or an area of the page. In axes the labels stay
    in the room the axes have, and off their lines, ticks, numbers and names.

    **Where a label stands.** `buff` from its curve, and at least that from every other curve and
    label, and from everything in `clear_of`; nearer its own curve than any other. Beside the crest
    of curves that rise and come down, else near the end, on one side for the whole family where
    that is clear, in the open where there is a choice. Between curves that run close together a
    label may stand nearer to them, at a third of `buff`, and the labels are drawn smaller, down to
    85%, with a warning. Where that is not enough the build stops and says what is in the way of
    which label.

    **A marked point** is named the same way, a `Dot` or a place `(x, y)` among the curves or alone:

        names = P.CurveLabels({curve: P.MathTex("f"), low: P.Text("minimum"), root: P.Text("root")}, within=ax)

    Its label takes the side of it that is clear, over it where there is a choice. With a point among
    them the labels keep off everything drawn on the axes so far by `ax.plot` and its like, whether
    it has a label or not; name other lines in `clear_of`. A point from `ax.c2p` cannot key a dict:
    give pairs, `[(ax.c2p(1, 2), label)]`.

    **A point that moves**, `P.Dot(ax.i2gp(x.value, curve))`, takes its label with it. The label is clear
    of everything wherever the point comes to rest while it shows, and goes round the point where it must
    change sides between two rests. It leaves a `LiveRange` plot with its dot. Make such labels before the
    first play, and fade one out before there is no room for it: from then on nothing keeps clear of it.

    `at` says where along the curve: "start", "end", "crest", or a share of its length from 0 to 1.
    `side` says on which side: `P.UP`, `P.DOWN`, `P.LEFT`, `P.RIGHT`. Each is one for all the labels
    or a dict by curve, `at={fast: "start"}`; a label may slide by its own length from `at`.

    **A label stays where it is.** It keeps clear of the whole of each curve, so it can be shown
    before its curve is drawn, by `Create` or by a value the curve reads (`t_range=(0, u.value)`,
    or `f(s * u.value)`): its place is then known when the scene is built, not before. Fade and
    restyle the curves and labels as you like, and move the plot with its labels as one,
    `P.VGroup(ax, *curves, names).animate.shift(P.UP)`. A curve that bends or moves away from
    its label stops the build: name its moving end with `P.LabelColumn`, or label the shape
    it has while the label shows, `{ax.plot(final_shape): label}`, a curve that need not be in the scene.

    **Labels made after a play** stand where the plays so far have left the plot, whether they moved
    it, scaled it or closed in on it (`LiveRange`). They are made for that view: fade them out before
    the next change of it.

    `names[curve]` is that curve's label, `names[dot]` that dot's. Place the plot first and make the labels last.
    """

    def __init__(self, labels, within, *, at=None, side=None, clear_of=(), buff: float = .12, key: str | None = None):
        super().__init__(key=key)
        self._plan = _Plan(_pairs(labels), within, at, side, clear_of, buff)
        self.add(*self._plan.labels)
        goes_with(self, *(m for m in (within, *self._plan.curves) if isinstance(m, Mobject)))
        for k, label in enumerate(self._plan.labels):
            label._curve_plan = self._plan, k
            for m in label.get_family():  # it may be shown without the others, and in parts
                if m.node is not None and getattr(m, "_settle_form", None) is None:
                    m._settle_form = self._plan.settle

    def __getitem__(self, which):
        if isinstance(which, (int, np.integer, slice)):
            return super().__getitem__(which)
        for k, (curve, label) in enumerate(zip(self._plan.curves, self._plan.labels)):
            if which is curve or which is label or isinstance(curve, _Spot) and curve.is_at(which):
                return self._submobjects[k]
        raise KeyError(f"{which!r} is neither a curve nor a label of these")


class _Spot:
    """A point given by its place `(x, y)`, numbers or expressions; `given` is the author's own object."""

    def __init__(self, given):
        try:
            self.xy, self.given = tuple(map(fold, as_point(given, "a point")[:2])), given
        except (TypeError, ValueError):
            self.xy = (math.nan,)
        if any(not is_expr(v) and not math.isfinite(v) for v in self.xy):
            raise TypeError("CurveLabels names a curve, an object drawn as a line such as ax.plot(f), or a point, a Dot or "
                            f"its place (x, y), not {given!r}")

    def in_copy(self, memo):
        xy = in_copy(self.xy, memo)
        return self if xy is self.xy else _Spot(in_copy(self.given, memo))

    def is_at(self, given) -> bool:
        return given is self.given or isinstance(given, (tuple, list)) and len(given) >= 2 and all(
            map(_same, self.xy, given))


def _is_point(curve) -> bool:
    return isinstance(curve, (Dot, _Spot))


def _pairs(labels) -> list:
    if isinstance(labels, Mapping):
        labels = labels.items()
    pairs = []
    for pair in labels:
        if not isinstance(pair, (tuple, list)) or len(pair) != 2:
            raise TypeError(f"CurveLabels takes {{curve: label}} or (curve, label) pairs, not {pair!r}")
        curve, label = pair
        if isinstance(curve, (tuple, list, np.ndarray)):
            curve = _Spot(curve)
        elif not isinstance(curve, Mobject) or is_view(curve) or isinstance(curve, Typeset):
            raise TypeError("CurveLabels names a curve, an object drawn as a line such as ax.plot(f), or a point, a Dot or "
                            f"its place (x, y), not {curve!r}")
        if not isinstance(label, Mobject) or is_view(label):
            hint = f": write P.Text({label!r})" if isinstance(label, str) else ""
            raise TypeError(f"a label is an object, not {label!r}{hint}")
        for other, name in pairs:
            if other is curve or isinstance(curve, _Spot) and isinstance(other, _Spot) and all(map(_same, curve.xy, other.xy)):
                what = "point" if _is_point(curve) else "curve"
                raise ValueError(f"CurveLabels has two labels for one {what}, {_named(name)} and {_named(label)}: put "
                                 "them in one label, P.VGroup(a, b).arrange()")
            if name is label:
                raise ValueError(f"CurveLabels has {_named(label)} twice: give each its own, a copy() of it")
        for n in _numbers(label):
            if n.value_tracker is not None and n.value_range is None:
                raise ValueError(f"CurveLabels: {_named(label)} holds a number that changes, and room is kept for the "
                                 "widest it can be: say how far it goes, P.DecimalNumber(value, value_range=(low, high))")
        pairs.append((curve, label))
    if not pairs:
        raise ValueError("CurveLabels needs at least one label")
    return pairs


class _Plan:
    """The curves, their labels and what they keep clear of, which the labels' copies share, unless the curves are copied
    with them."""

    def __init__(self, pairs, within, at, side, clear_of, buff):
        self.site, clear_of = call_site(), [clear_of] if isinstance(clear_of, Mobject) else list(clear_of)
        self.curves, self.labels = [c for c, _ in pairs], [n for _, n in pairs]
        if not isinstance(within, Area) and not _is_axes(within):
            raise TypeError(f"CurveLabels: within= is the axes the curves are drawn on or an area, page.area(\"name\"), "
                            f"not {within!r}")
        if not isinstance(buff, numbers.Real) or not 0 < buff < math.inf:
            raise ValueError(f"buff is a distance in scene units, above 0, not {buff!r}")
        for m in clear_of:
            if not isinstance(m, Mobject) or is_view(m):
                raise TypeError(f"clear_of= is the objects the labels keep off, not {m!r}")
        self.within, self.buff, self.clear_of = within, float(buff), clear_of
        self.drawn = []  # what else is on the axes, which nobody named: a point stands among it
        if any(map(_is_point, self.curves)) and not isinstance(within, Area):
            named = {id(p) for m in (*self.curves, *clear_of) if isinstance(m, Mobject) for p in m.get_family()}
            self.drawn = [m for m in within._drawn() if id(m) not in named]
        ats = self._each("at", at, _at)
        for k, curve in enumerate(self.curves):
            if ats[k] is not None and _is_point(curve):
                if isinstance(at, Mapping) or all(map(_is_point, self.curves)):
                    raise ValueError(f"at={ats[k]!r} is a place along a curve, and {self._called(k)} is one: side= says on "
                                     "which side of it its label stands")
                ats[k] = None  # said of the curves
        self.wishes = [Wish(a, s) for a, s in zip(ats, self._each("side", side, _side))]
        rooms = [self._kept(label) for label in self.labels]
        self.sizes = [tuple(room[2:] - room[:2]) for room in rooms]
        # From the middle of the room a label keeps to the label's own: not one, where a number in it grows.
        self.off = [(b[:2] + b[2:] - room[:2] - room[2:]) / 2 for b, room in zip(map(_box, self.labels), rooms)]
        self.live = [any(n.value_tracker is not None for n in _numbers(label)) for label in self.labels]
        self.stores, self._asked, self.state, self.standing = None, None, None, None
        self.follow: dict[int, moving_points.Follow] = {}  # of the points that follow a value, by their place in the list
        script = plain_reads.HOOK[0]
        scene = None if script is None else script._scene()
        self.played = [] if scene is None else list(scene._plays)  # what a read made here has seen
        try:
            try:
                found = self._look(Reads())
            except (DiagnosticError, Unread) as e:  # a play has scaled or turned it, say
                if not self.played or self._stand(script) is None:
                    raise e from None
                found = self.standing[0]
            else:
                if self.played and self._stand(script) and not self._alike(found, self.standing[0]):
                    found = self.standing[0]  # turned in its own box, which its corners do not tell
                else:
                    self.standing = None
        except Later:
            if self.played:
                self._stand(script)
            self.stores = [Tracker(label="place") for _ in self.labels]
            for k, curve in enumerate(self.curves):
                if _is_point(curve) and any(map(is_expr, at := self._center(curve))):
                    self.follow[k] = moving_points.Follow(at)
                    self.stores[k] = self.follow[k].by
            for t in self.stores:
                t.found_at_build = True
            for k, (label, t) in enumerate(zip(self.labels, self.stores)):
                self._put(label, self.follow[k].place() if k in self.follow else (t.read("value", 0), t.read("value", 1)), 1.)
                if k in self.follow:  # and is seen where it is, at the edge of a live plot
                    label._at_plot_point(self._mark(k))
        except Unread as e:
            raise ValueError(f"CurveLabels: {e}") from None
        else:
            places, scale = self._choose(*found, "CurveLabels")
            for label, place, off in zip(self.labels, places, self.off):
                self._put(label, place + scale * off, scale)
            self.state = None if self.standing else self._state(*found[:2])
        self.stood = [_stands(m) for label in self.labels for m in label.get_family() if m.node is not None]

    def in_copy(self, memo):
        curves = [c.in_copy(memo) if isinstance(c, _Spot) else memo.get(id(c), c) for c in self.curves]
        if all(a is b for a, b in zip(curves, self.curves)):
            return self
        new = copy.copy(self)
        new.curves, new._asked = curves, None
        new.labels, new.clear_of, new.drawn = ([memo.get(id(m), m) for m in held] for held in (self.labels, self.clear_of,
                                                                                                self.drawn))
        new.within = memo.get(id(self.within), self.within)
        if self.standing:
            new.standing = self.standing[0], [(memo.get(id(node), node), prop) for node, prop in self.standing[1]]
        if self.stores is not None:
            new.stores, new.follow = [Tracker(label="place") for _ in self.stores], {}
            for k, (a, b) in enumerate(zip(self.stores, new.stores)):
                memo[id(a)], b.found_at_build = b, True
                if k in self.follow:
                    new.follow[k] = moving_points.Follow(in_copy(self.follow[k].at, memo), b)
        return new

    def _each(self, name, given, check) -> list:
        if not isinstance(given, Mapping):
            return [check(given)] * len(self.curves)
        def names(c, own) -> bool:
            return c is own or isinstance(own, _Spot) and own.is_at(c)

        for c in given:
            if all(not names(c, own) for own in self.curves):
                raise KeyError(f"{name}= has {c!r}, which is none of the curves and points labelled")
        return [check(next((v for c, v in given.items() if names(c, own)), None)) for own in self.curves]

    def _put(self, label, place, scale) -> None:
        """Its middle at `place`, as the values it follows start."""
        if scale != 1.:
            label.scale(scale)
        box = _box(label)
        label.shift(as_point([place[k] - float(box[k] + box[k + 2]) / 2 for k in (0, 1)]))

    def _kept(self, label) -> np.ndarray:
        """The box a label needs, with every number in it as wide as it can be."""
        _check_numbers(label, self.site, "CurveLabels")
        try:
            room = _kept_room(label)
        except (NotImplementedError, TypeError, ValueError) as e:
            raise ValueError(f"CurveLabels cannot measure {_named(label)}: {e}") from None
        if not np.isfinite(room).all() or np.any(room[2:] <= room[:2]):
            raise ValueError(f"CurveLabels cannot measure {_named(label)}: give a label that draws something")
        return room

    # -- what is drawn -----------------------------------------------------------------------
    def _called(self, k: int) -> str:
        key, what = getattr(self.curves[k], "key", None), "point" if _is_point(self.curves[k]) else "curve"
        return f"the {what} {key!r}" if key else f"the {what} of {_named(self.labels[k])}"

    def _stand(self, script):
        """What is drawn as the plays so far leave it, and the values that is at (`standing`): None
        where the script cannot tell. It is measured on copies, which stand as their originals do."""
        reads = Reads(state=script)
        try:
            things = [*self.curves, *([] if isinstance(self.within, Area) else [self.within]), *self.clear_of, *self.drawn]
            copies = {id(m): m.copy() for m in things if isinstance(m, Mobject)}
            self.standing = self._look(reads, lambda m: copies.get(id(m), m)), list(reads.at_line.values())
        except (DiagnosticError, Later, NotImplementedError, TypeError, Unread):
            self.standing = None
        return self.standing

    @staticmethod
    def _alike(a, b) -> bool:
        """Whether two of `_look` have everything in one place."""
        def points(found):
            curves, marks, _ = found
            return [r for c in curves for r in c.runs] + [p for m in marks for p in (m.points, m.boxes, *m.fills)]

        a, b = points(a), points(b)
        return len(a) == len(b) and all(p.shape == q.shape and np.allclose(p, q, atol=1e-6) for p, q in zip(a, b))

    def _look(self, reads: Reads, standing=None, drawn: bool = True) -> tuple:
        """The curves, what else is drawn and the room there is; `standing` gives what stands for
        each where the plays have left it. Without `drawn`, less what nobody named."""
        room, marks = self._room(reads, standing, drawn)
        curves = []
        for k, curve in enumerate(self.curves if standing is None else map(standing, self.curves)):
            if _is_point(curve):
                curves.append(self._point(k, curve, reads, standing))
                continue
            try:
                runs, whole = reads.once(("curve", k), lambda curve=curve: line_of(curve, reads, room))
            except Unread as e:
                raise Unread(f"{self._called(k)} cannot be read before the scene plays: {e}. {_STILL}") from None
            if (by := self._carried(curve, self._called(k), reads, standing)).any():
                runs, whole = line_of(curve, reads, _shifted(room, -by))
            if not whole:
                raise Unread(f"{self._called(k)} does not only grow along itself as the values it follows change: it "
                             f"bends or moves, and {_named(self.labels[k])} would stay where it is. Name a point of it "
                             f"that moves with P.LabelColumn([(point, label)]), or keep the label for one of its "
                             f"shapes: {_STILL}")
            if not runs:
                raise Unread(f"{self._called(k)} draws nothing in {self._where()}: nothing there can carry "
                             f"{_named(self.labels[k])}")
            curves.append(Curve(self._called(k), [run + by for run in runs], reach_of(curve, reads)))
        return curves, marks, room

    def _point(self, k, spot, reads: Reads, standing) -> Point:
        """A marked point where it stands: the middle of its dot, and how far that reaches."""
        name = self._called(k)

        def measured(reads):
            with plain_reads.Off():
                reach = 0. if isinstance(spot, _Spot) else spot.get_width() / 2
            return [reads.over(list(self._center(spot))), reads.over([reach])], None

        by = np.zeros(2) if isinstance(spot, _Spot) else self._carried(spot, name, reads, standing)
        try:
            (at, reach), _ = reads.rows(("point", k), measured)
        except Unread as e:
            raise Unread(f"{name} cannot be read before the scene plays: {e}") from None
        at, reach = at.reshape(-1, 2), float(reach.max())
        if np.ptp(at, axis=0).max() > 1e-6 and k not in self.follow:
            raise Unread(f"{name} moves, and {_named(self.labels[k])} would stay where it is. Name it with "
                         "P.LabelColumn([(point, label)])")
        return Point(name, [at[:1] + by], reach + (0. if isinstance(spot, _Spot) else reach_of(spot, reads)))

    def _mark(self, k: int):
        """A marked point as the author gave it: a dot, or a place."""
        return self.curves[k].given if isinstance(self.curves[k], _Spot) else self.curves[k]

    @staticmethod
    def _center(spot) -> tuple:
        if isinstance(spot, _Spot):
            return spot.xy
        with plain_reads.Off():
            return tuple(map(fold, spot.get_center()[:2]))

    def _carried(self, mob, name, reads: Reads, standing) -> np.ndarray:
        """How far the plays so far have shifted `mob`, for labels made after them."""
        if reads.known or not self.played or standing is not None:
            return np.zeros(2)
        now = np.array([mob.get_corner(c) for c in (DL, UR)], dtype=float)
        with plain_reads.Off():
            base = np.array([mob.get_corner(c) for c in (DL, UR)], dtype=float)
        by = now - base
        if np.abs(by[0] - by[1]).max() > 1e-6:
            raise Unread(_played_on(name))
        return by[0, :2]

    def _where(self) -> str:
        return self.within._label() if isinstance(self.within, Area) else "the axes"

    def _room(self, reads, standing, drawn: bool = True) -> tuple:
        stand = standing or (lambda m: m)
        named = []
        if isinstance(self.within, Area):
            room = tuple(float(v) for v in (self.within.x0, self.within.y0, self.within.x1, self.within.y1))
        else:
            ax = stand(self.within)
            named = [(*part, ax) for part in _parts_of_axes(ax)]
            fitted = getattr(ax, "_room", None)
            if fitted is not None:
                area, then = fitted
                now = ax._corners()
                turn = np.linalg.solve(then[1:] - then[0], now[1:] - now[0])
            if fitted is not None and abs(turn[0, 1]) + abs(turn[1, 0]) > 1e-6:
                raise Unread("the axes are turned or sheared, so the room they have is no rectangle of the page: give the "
                             "labels an area, within=P.Area(x0, y0, x1, y1), or make them first and turn it all as one")
            boxes = [reads.mark(("axes", n), "", parts, (-1e3, -1e3, 1e3, 1e3)) for n, (_, parts, _) in enumerate(named)]
            by = self._carried(ax, "the plot", reads, standing)
            at = np.concatenate([b.boxes.reshape(-1, 2) for b in boxes] + [b.points for b in boxes]) + by
            room = (*at.min(axis=0), *at.max(axis=0))
            if fitted is not None:  # the area the axes were made for, where they stand now
                ends = (np.array([[area.x0, area.y0], [area.x1, area.y1]]) - then[0]) @ turn + now[0] + by
                room = tuple(map(float, (*np.minimum(room[:2], ends.min(axis=0)), *np.maximum(room[2:], ends.max(axis=0)))))
        for m in self.clear_of:
            at = stand(m)
            named += [(*part, at) for part in (_parts_of_axes(at) if _is_axes(m) else [(_called(m), pieces(at))])]
        named += [(_drawn_name(m), pieces(at := stand(m)), at) for m in self.drawn if drawn]
        marks = []
        for n, (name, parts, whole) in enumerate(named):
            by = self._carried(whole, name, reads, standing)
            try:
                mark = reads.mark(("mark", n), name, parts, _shifted(room, -by))
                marks.append(Mark(name, mark.points + by, mark.reach, [f + by for f in mark.fills],
                                  mark.boxes + np.tile(by, 2)))
            except Unread as e:
                raise Unread(f"{name} cannot be kept clear of: {e}. Name in its place a still object that covers "
                             "where it goes; it need not be in the scene") from None
        return room, marks

    # -- the places --------------------------------------------------------------------------
    def _choose(self, curves, marks, room, who, which=None, more=None) -> tuple:
        """The labels' middles and the scale they are drawn at, 1 where there is room: of all of them,
        or of those `which` lists. `more` is what each alone keeps off."""
        which = range(len(self.labels)) if which is None else which
        sizes, wishes = [self.sizes[k] for k in which], [self.wishes[k] for k in which]
        smallest = 1. if self.follow or any(self.live[k] for k in which) else SMALLEST
        tries = [(1., 2), *([(.92, 2), (smallest, 2)] if smallest < 1 else []), (smallest, 3)]
        for scale, closest in tries:
            try:
                places = choose(curves, [(w * scale, h * scale) for w, h in sizes], room, marks, self.buff, wishes, closest,
                                more)
            except NoPlace as e:
                last, last.which = e, which[e.which]
                continue
            if scale != 1.:
                warnings.warn_explicit(AreaFitWarning(
                    f"{who}: {self._refused(last, brief=True)}, so the labels are drawn at {scale:g} of their size"),
                    AreaFitWarning, *self.site)
            return places, scale
        for scale in (.75, .65, .55):  # what to write instead
            try:
                choose(curves, [(w * scale, h * scale) for w, h in sizes], room, marks, self.buff, wishes, 3, more)
            except NoPlace:
                continue
            raise ValueError(f"{who}: {self._refused(last)}. All of them fit at {scale:g} of their size")
        raise ValueError(f"{who}: {self._refused(last)}")

    def _refused(self, e: NoPlace, brief: bool = False) -> str:
        label, curve, wish = _named(self.labels[e.which]), self._called(e.which), self.wishes[e.which]
        if e.blocks and e.blocks[0][0] == "crest":
            return (f'{curve} has no crest to put {label} at: it does not rise and come down again in {self._where()}. '
                    'Give at="end", at="start" or a share of its length')
        point = _is_point(self.curves[e.which])
        asked = " and ".join(([] if wish.at is None else [f"at={wish.at!r}"])
                             + ([] if wish.side is None else [f"side={_SIDES[wish.side]}"]))
        said = f"no clear place for {label} beside {curve}" + (f" with {asked}" if asked else "") + (e.when and " " + e.when)
        if brief:
            return said
        names = [n or f"the edge of {self._where()}" for n, _ in e.blocks[:3]]
        if e.why:
            why = e.why
        elif e.alone:
            why = "it has places, but the labels of " + _listed(names) + " need them"
        elif names:
            why = "in its way are " + _listed(names)
        else:
            why = "its curve runs the other way there"
        first = "Leave out what is asked, or give" if asked else "Give"
        if point:
            return (f"{said}: {why}. {first} smaller type or a shorter label, or more room; or put it in the margin with a "
                    "line to its point, P.LabelColumn([(point, label)], within=area)")
        return (f"{said}: {why}. {first} smaller type or shorter labels, fewer curves in one plot, or more room; or name "
                f"a point of the curve in the margin, P.LabelColumn([(point, label)], within=area)")

    # -- at the compile ------------------------------------------------------------------------
    def settle(self, compiler) -> None:
        """Finds the places that waited for the timeline, and checks that no curve leaves its label.
        Asked by every part of a label the scene reaches, and done once in a compile."""
        done = vars(compiler).setdefault("_curve_labels_settled", set())
        if id(self) in done:
            return
        done.add(id(self))
        who = f"CurveLabels (made at {self.site[0]}:{self.site[1]})"
        if self.stores is not None and any(
                len(a) != len(b) or not all(map(_same, a, b)) for a, b in zip(self.stood, (
                    _stands(m) for label in self.labels for m in label.get_family() if m.node is not None))):
            raise ValueError(f"{who}: a label was moved after the labels were made, or its size changed. A curve among "
                             "these is drawn by a value, so their places are found when the scene is built: place the "
                             "plot first and make the labels last, and say where one stands with at= and side=")
        held = {id(h) for h in compiler._declaring_handles()}
        shown = [label for label in self.labels if any(id(m) in held for m in label.get_family())]
        moved = None
        try:
            moved = self._refuse_moves(compiler, shown, who)
            if self.standing and self.stores is None:
                return self._refuse_values(compiler, shown, who)
            if moved and self.stores is None:
                return  # the plot was moved, and then the labels were made for where it is
            if moved:
                moved += (", and the places of these labels are found when the scene is built, a curve among them being "
                          "drawn by a value: make the labels before the first play")
                if not self.standing:
                    raise ValueError(f"{who}: {moved}")
            reads = Reads(compiler)
            if self.follow and (keys := moving_points.followed(self, reads)):
                if moved or self.standing and self.played:
                    raise ValueError(f"{who}: a point among these moves with a value, and the labels were made after a play: "
                                     "make the labels before the first play, and fade them in where they are to show")
                return self._settle_moving(compiler, reads, keys, held, who)
            found = self.standing[0] if moved else self._look(reads)
        except Unread as e:
            if not self.standing:
                raise ValueError(f"{who}: {e}") from None
            found = self.standing[0]  # a value moved it before the labels were made, and may move it no more
        if self.standing and found is self.standing[0]:
            self._refuse_values(compiler, shown, who, moved)
        if self.stores is None:
            self._check_still(*found, who)
            self._check_new(compiler, held, found[2], who, [(label.get_center()[:2], (label.width, label.height))
                                                            for label in self.labels])
            return
        curves, marks, room = found
        asked = [room, *((c.reach, [a.tobytes() for a in c.runs]) for c in curves),
                 *((m.reach, m.points.tobytes(), m.boxes.tobytes(), [f.tobytes() for f in m.fills]) for m in marks)]
        if self._asked is None or self._asked[0] != asked:
            self._asked = asked, self._choose(*found, who)
        places, scale = self._asked[1]
        if not self.standing:
            self._check_new(compiler, held, room, who, [(at, (w * scale, h * scale)) for at, (w, h) in zip(places, self.sizes)])
        self._keep(compiler, places, scale, reads)

    def _settle_moving(self, compiler, reads, keys, held, who) -> None:
        """The same where a point moves: its label goes with it (`moving_points`)."""
        if not isinstance(self.within, Area):  # made before the labels or after them: they are placed now
            known = {id(p) for m in (*self.curves, *self.clear_of, *self.drawn) if isinstance(m, Mobject)
                     for p in m.get_family()}
            self.drawn += [m for m in self.within._drawn() if id(m) not in known and id(m) in held]
        try:
            places, scale = moving_points.place(self, compiler, reads, keys, who, self._shown(compiler), _on_screen)
        except NoPlace as e:
            raise ValueError(f"{who}: {self._refused(e)}") from None
        self._keep(compiler, places, scale, reads)

    def _shown(self, compiler) -> list:
        """`_on_screen` of each label, with its copies, which stand where it does."""
        spans = [[] for _ in self.labels]
        for h in compiler._declaring_handles():
            plan, k = vars(h).get("_curve_plan", (None, 0))
            if plan is self:
                spans[k] += _on_screen(compiler, h)
        return [_joined(s) for s in spans]

    def _keep(self, compiler, places, scale, reads) -> None:
        """Puts the places found in the stores."""
        compiler.core.enroll(*self.stores)
        for k, (t, place, off) in enumerate(zip(self.stores, places, self.off)):
            if place is None:  # its point moves: the offset is kept
                continue
            if k in self.follow:  # from its point, which stands
                t.value = tuple(map(float, place + off - reads.over(list(self.follow[k].at)).reshape(-1, 2)[0]))
            else:
                t.value = tuple(map(float, place + scale * off))
        if scale != 1.:
            for label in self.labels:
                for node in _tops(label):  # about the store, which is the label's middle
                    compiler.core.enroll(node)
                    moved = [split_constant(v) for v in authored(node, "translation")]
                    node.translation = tuple(c * scale if e is None else e + c * scale for e, c in moved)
                    node.scale = tuple(v * scale for v in authored(node, "scale"))

    def _state(self, curves, marks) -> list:
        """Where everything is, from the first label: the same for as long as it all moves as one."""
        at = np.array([np.asarray(n.get_corner(c), dtype=float)[:2] for n in self.labels for c in (DL, UR)])
        return [a - at[0] for a in (at, *(r for c in curves for r in c.runs), *(m.points for m in marks),
                                    *(m.boxes.reshape(-1, 2) for m in marks), *(f for m in marks for f in m.fills))] + [
            np.array([c.reach for c in curves]), np.array([m.reach for m in marks])]

    def _check_still(self, curves, marks, room, who) -> None:
        """Refuses labels that something was moved or drawn wider under, or that were moved, after
        they were made."""
        now = self._state(curves, marks)
        if len(now) == len(self.state) and all(a.shape == b.shape and np.allclose(a, b, atol=1e-6)
                                               for a, b in zip(now, self.state)):
            return
        for k, label in enumerate(self.labels):
            at = np.asarray(label.get_center(), dtype=float)[None, :2]
            half = np.array([[label.width / 2, label.height / 2]], dtype=float)
            own = to_curve(at, half, curves[k])[0]
            gaps = [(to_curve(at, half, c)[0], c.name) for j, c in enumerate(curves) if j != k]
            near = [name for gap, name in gaps if gap <= own] + [m.name for m in marks if to_mark(at, half, m)[0] < .02]
            if own < .02 or own > 3 * self.buff or near:
                what = (f"now touches {near[0]} or is nearer to it" if near else
                        "now touches its curve" if own < .02 else "is no longer beside its curve")
                if near and any(m.name == near[0] and m.fills for m in marks) and len(now) != len(self.state):
                    raise ValueError(f"{who}: {_named(label)} {what}: it is filled after the labels were made. Fill it "
                                     "first, or give the label other room")
                if any(len(a) != len(b) or np.any(a > b + 1e-6) for a, b in zip(now[-2:], self.state[-2:])):
                    raise ValueError(f"{who}: {_named(label)} {what}: a line is drawn wider after the labels were made. "
                                     "Give the labels more room, buff=, or make them for the wide line")
                raise ValueError(f"{who}: {_named(label)} {what}: something was moved after the labels were made. "
                                 "Place the plot and what is on it first and make the labels last, or move them all as "
                                 "one, P.VGroup(ax, *curves, names)")

    def _check_new(self, compiler, held, room, who, places) -> None:
        """Refuses the label of a point that a plot made after the labels runs through while both show."""
        if isinstance(self.within, Area) or not any(map(_is_point, self.curves)):
            return
        known, reads = {id(m) for m in self.drawn}, Reads(compiler)
        named = {id(p) for m in (*self.curves, *self.clear_of) if isinstance(m, Mobject) for p in m.get_family()}
        for m in self.within._drawn():
            if id(m) in known or id(m) in named or id(m) not in held:
                continue
            try:
                mark = mark_of("", pieces(m), reads, room)
            except Unread:
                continue
            for label, (at, size), shown in zip(self.labels, places, self._shown(compiler)):
                at, half = np.asarray(at, dtype=float)[None], np.asarray(size, dtype=float) / 2
                if to_mark(at, half, mark)[0] < .02 and together(shown, _on_screen(compiler, m)):
                    raise ValueError(f"{who}: {_drawn_name(m)} was drawn after the labels were made, and runs through "
                                     f"{_named(label)}: make the labels last, or fade that one out before "
                                     "the other comes")

    def _refuse_moves(self, compiler, shown, who) -> str | None:
        """Every animation that moves a curve, or a thing to keep clear of, moves the labels with
        it, or finds them gone. Says what an animation played before the labels were made moves."""
        from palladion.timeline.animation import played

        seen, before = {id(played(p)) for p in self.played}, None
        things = [(self._called(k), c) for k, c in enumerate(self.curves) if not isinstance(c, _Spot)]
        things += [(_called(m), m) for m in ([] if isinstance(self.within, Area) else [self.within]) + self.clear_of]
        moves = [(name, m, _movers(compiler, m)) for name, m in things]
        for m in self.drawn:  # one may become another of them, which the labels keep off too
            moves.append((_drawn_name(m), m, {k: v for k, v in _movers(compiler, m).items() if k[0] != "morph" or all(
                getattr(v, "target_mobject", None) is not d for d in self.drawn)}))
        for label in shown:
            own = _movers(compiler, label)
            for name, m, movers in moves:
                for key, item in movers.items():
                    if seen and _within(compiler, item, seen):
                        if not self.standing and (key[0] == "morph" or _turns(compiler, item, m)):
                            raise ValueError(f"{who}: {_played_on(name)}: {type(item).__name__} at "
                                             f"{item.site[0]}:{item.site[1]}")
                        before = f"{type(item).__name__} at {item.site[0]}:{item.site[1]} moves {name} first"
                        continue
                    if key not in own and not _gone(compiler, label, item):
                        verb = "changes the shape of" if key[0] == "morph" else "moves"
                        raise ValueError(
                            f"{who}: {type(item).__name__} at {item.site[0]}:{item.site[1]} {verb} {name}, and "
                            f"{_named(label)} would stay where it is. Move them as one, P.VGroup(ax, *curves, "
                            "names).animate.shift(...), or fade the label out by then, and make another for what "
                            "comes after")
                for key, item in own.items():
                    if key not in movers and m is self.curves[self.labels.index(label)]:
                        raise ValueError(
                            f"{who}: {type(item).__name__} at {item.site[0]}:{item.site[1]} moves {_named(label)} away "
                            f"from {name}. Move them as one, P.VGroup(ax, *curves, names).animate.shift(...)")
        return before


    def _refuse_values(self, compiler, shown, who, moved=None) -> None:
        """Labels placed where the plays before them left the plot: no later animation changes a value
        it is drawn from, or finds them gone."""
        from palladion.timeline.animation import played

        seen = {id(played(p)) for p in self.played}
        for node, prop in self.standing[1]:
            for item in compiler.writers(node, prop):
                left = [label for label in shown if not _gone(compiler, label, item)]
                if left and not _within(compiler, item, seen):
                    raise ValueError(f"{who}: " + (moved or (
                        f"{type(item).__name__} at {item.site[0]}:{item.site[1]} changes a value the plot is drawn from, "
                        f"and {_named(left[0])} would stay where it is. Fade the label out by then, and make another for "
                        "what comes after, or " + (
                            "make the labels before the first play, and they go with their points" if any(
                                _is_point(c) and any(map(is_expr, self._center(c))) for c in self.curves) else
                            "name a point that moves with P.LabelColumn([(point, label)])"))))


# -- the axes ----------------------------------------------------------------------------------

def _is_axes(mob) -> bool:
    return isinstance(mob, Mobject) and not is_view(mob) and all(hasattr(mob, a) for a in ("x_axis", "y_axis", "c2p"))


def _parts_of_axes(ax) -> list:
    """What axes draw that a label keeps off, by name, in `pieces`: a plane's background lines are
    not among it."""
    axes = ax.x_axis, ax.y_axis
    text = [p for axis in axes for t in (getattr(axis, "numbers", None), getattr(axis, "labels", None)) if t is not None
            for p in pieces(t)]
    held = {id(p) for p in text}
    lines = [*axes, *([zero] if (zero := getattr(ax, "zero_line", None)) is not None else [])]
    out = [("the lines of the axes", [p for m in lines for p in pieces(m) if id(p) not in held]),
           ("the numbers of the axes", text)]
    for name in (getattr(ax, "x_name", None), getattr(ax, "y_name", None)):
        if name is not None:
            out.append((f"the name of the axis, {_called(name)}", pieces(name)))
    if (more := getattr(ax, "axis_labels", None)) is not None:
        out.append(("the names of the axes", pieces(more)))
    return out


def _drawn_name(mob) -> str:
    what = "plot" if hasattr(mob, "_plotted_on") else type(mob).__name__
    return f"the {what} {mob.key!r}" if getattr(mob, "key", None) else f"another {what} on the axes"


def _shifted(room, by) -> tuple:
    return room[0] + by[0], room[1] + by[1], room[2] + by[0], room[3] + by[1]


def _called(mob) -> str:
    if isinstance(mob, Typeset):
        return _named(mob).removeprefix("the label ")
    key = getattr(mob, "key", None)
    return f"the {type(mob).__name__} {key!r}" if key else f"the {type(mob).__name__}"


def _listed(names) -> str:
    return names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1]


def _at(v):
    if v is None or v in _AT:
        return v
    if isinstance(v, str) or not isinstance(v, numbers.Real) or not 0 <= v <= 1:
        raise ValueError(f'at={v!r}: "start", "end", "crest" or a share of the curve\'s length, from 0 to 1')
    return float(v)


def _side(v):
    if v is None:
        return None
    side = tuple(np.asarray(v, dtype=float))
    if side not in _SIDES:
        raise ValueError(f"side is P.UP, P.DOWN, P.LEFT or P.RIGHT, not {v!r}")
    return side


# -- what the timeline does ----------------------------------------------------------------------

def _tops(label) -> list:
    """The nodes that carry a label's drawing, each under no other of them."""
    nodes = {id(n): n for n in family_nodes([label], "CurveLabels")}
    return [n for n in nodes.values() if n.parent is None or id(n.parent) not in nodes]


def _nodes(mobs) -> dict:
    """The nodes `mobs` are drawn by, down to a text's own and not its letters', by id."""
    out, stack = {}, family_nodes(mobs, "CurveLabels")
    while stack:
        n = stack.pop()
        if id(n) not in out:
            out[id(n)] = n
            if not isinstance(n, (Text, Equation)):
                stack += n.children
    return out


def _movers(compiler, mob) -> dict:
    """The animations that move `mob` or change its shape, each under what it does: two plain
    shifts by one vector over the same frames are one move."""
    from palladion.morph.fade import FadeTransform
    from palladion.morph.kin import TransformFromCopy
    from palladion.morph.matching import TransformMatchingShapes
    from palladion.morph.morphing import Morphing

    nodes = _nodes([mob])
    for n in list(nodes.values()):
        while (n := n.parent) is not None:
            nodes[id(n)] = n
    out = {}
    for node in nodes.values():
        for prop in _PLACING:
            for item in compiler.writers(node, prop) if hasattr(type(node), prop) else ():
                if not _returns(item):
                    out[_move(compiler, item)] = item
    for item in compiler.items:
        if isinstance(item, (Morphing, FadeTransform, TransformMatchingShapes)) and not isinstance(item, TransformFromCopy):
            if nodes.keys() & _nodes(item.mobjects[:1]).keys():
                out["morph", id(item)] = item
    return out


def _played_on(name) -> str:
    return (f"{name} was scaled, turned or bent by a play before these labels were made: make them before that play, and "
            "animate them with the plot")


def _turns(compiler, item, mob) -> bool:
    """Whether an animation does more to `mob` than shift it."""
    nodes = list(_nodes([mob]).values())
    for n in nodes[:]:
        while (n := n.parent) is not None:
            nodes.append(n)
    return any(w is item for n in nodes for prop in _PLACING[1:] if hasattr(type(n), prop) for w in compiler.writers(n, prop))


def _within(compiler, item, plays) -> bool:
    """Whether an animation is one of `plays` or inside one."""
    while item is not None and id(item) not in plays:
        place = compiler.places.get(id(item))
        item = None if place is None else place.parent
    return item is not None


def _move(compiler, item) -> tuple:
    by, _ = _one_shift(compiler, item)
    if by is None or any(not isinstance(v, (int, float)) for v in by):
        return "move", id(item)
    try:
        frames = compiler.solved_frame(item, "start"), compiler.solved_frame(item, "end")
    except (DiagnosticError, NotImplementedError, RuntimeError, ValueError):
        return "move", id(item)
    return "shift", tuple(round(float(v), 9) for v in by), frames, item.rate_func


def _gone(compiler, label, item) -> bool:
    """Whether the label, every part of it, has left the screen by the end of `item`, for good."""
    parts = [p for whole in pieces(label) or [label] for p in (
        whole.submobjects if getattr(whole, "KEEPS_ROOM", False) else [whole])]
    return all(_part_gone(compiler, part, item) for part in parts)


def _on_screen(compiler, mob) -> list[tuple[float, float]]:
    """The spans of frames in which any part of `mob` may be drawn, by what the animations bring on and take
    off (what `timeline.presence` draws by). Where that is not certain they are longer than it shows, and they
    are all of time where nothing is known."""
    if "_screen_changes" not in vars(compiler):
        compiler._screen_changes = list(_changes(compiler))
    present = vars(compiler).get("present")
    present, spans = compiler._present_now() if present is None else present, []
    for node in _nodes([mob]).values():
        chain, up = {id(node)}, node
        while (up := up.parent) is not None:
            chain.add(id(up))
        own = [c[:4] for c in compiler._screen_changes if chain & c[4] or id(node) in c[5]]
        if any(math.isnan(f) for _, _, start, end in own for f in (start, end)):
            return [(-math.inf, math.inf)]
        since = -math.inf if id(node) in present else None
        for frame, on in sorted((start if at == "start" else end, at != "off") for item, at, start, end in own
                                if at != "off" or not any(b != "off" and other is not item and start <= first < end
                                                          for other, b, first, _ in own)):  # brought back meanwhile
            if on and since is None:
                since = frame
            elif not on and since is not None:
                spans, since = [*spans, (since, frame)], None
        if since is not None:
            spans.append((since, math.inf))
    return _joined(spans) or [(-math.inf, math.inf)]


def _joined(spans) -> list[tuple[float, float]]:
    out = []
    for a, b in sorted(spans):
        if out and a <= out[-1][1]:
            out[-1] = out[-1][0], max(b, out[-1][1])
        else:
            out.append((a, b))
    return out


def _changes(compiler):
    """Each animation that brings nodes on at its "start" or "end" or takes them "off", with its frames, the
    nodes, and what those are parts of, which it brings on in part. What becomes another thing is on as long
    as it does."""
    from palladion.timeline.animation import Animation

    for item in compiler.items:
        if not isinstance(item, Animation):
            continue
        swaps, late = compiler.replacements.of(item), [h for h, _ in item.introduces_at_end()]
        joins = item._presence()[0] if getattr(item, "_layout_calls", None) else ()  # a pose of a container
        for at, handles in (("start", [*item.introduces(), *(h for h, _ in swaps), *late, *joins]), ("end", late),
                            ("off", [*item.removes(), *(h for _, h in swaps)])):
            if nodes := {id(n): n for h in handles for n in compiler._nodes_at(item, h)}:
                wholes = set()
                for n in nodes.values() if at != "off" else ():
                    while (n := n.parent) is not None:
                        wholes.add(id(n))
                yield item, at, *_frames(compiler, item), nodes.keys(), wholes


def _frames(compiler, item) -> tuple[float, float]:
    """The frames an animation starts at and has cleaned up by: a member of a group with the group."""
    from palladion.timeline.composition import AnimationGroup

    start, end = (moving_points.frame_of(compiler, item, at) for at in ("start", "end"))
    while (place := compiler.places.get(id(item))) is not None and (item := place.parent) is not None:
        first, last = (moving_points.frame_of(compiler, item, at) for at in ("start", "end"))
        start = first if math.isnan(start) else start
        end = last if math.isnan(end) else max(end, last) if isinstance(item, AnimationGroup) else end
    return start, end


def _part_gone(compiler, label, item) -> bool:
    from palladion.timeline.animation import manim_flags

    mine, off, on = _nodes([label]).keys(), [], []
    for other in compiler.items:
        introduces, removes = manim_flags(other)
        if (introduces or removes) and mine & _nodes(other.mobjects).keys():
            try:
                (off if removes else on).append(compiler.solved_frame(other, "end" if removes else "start"))
            except (DiagnosticError, NotImplementedError, RuntimeError, ValueError):
                return removes
    if not off:
        return False
    try:
        end = compiler.solved_frame(item, "end")
    except (DiagnosticError, NotImplementedError, RuntimeError, ValueError):
        return True
    left = [f for f in off if f <= end]
    return bool(left) and not any(f >= max(left) for f in on)


__all__ = ["CurveLabels"]
