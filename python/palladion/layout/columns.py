"""A column of labels that keep apart (docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md).

**The rule.** The labels keep one order. Each stands level with its mark, or as near as a
minimum gap allows: the places whose summed squared distance from the marks is least. Take
the labels' own sizes and the gaps away and what remains must not decrease along the order,
so the best places are an isotonic regression: neighbours out of order are pooled at their
mean until none is. A limit at either end clips the result, and the clipped places are
still the best ones.

`apart` computes it from numbers, by pooling. `apart_live` computes it from expressions, in
the closed form of the same regression: place i is the largest, over a <= i, of the
smallest, over b >= i, of the mean over a..b. It chooses nothing, so it holds at every
instant and moves without jumps when the marks do.

The closed form takes n**3 / 6 means over all the places of n labels. Each mean is one
subtraction of two running sums, which are stored, and so are the places, since the engine
shares nothing between two properties' programs. A store is a `Tracker` node
(`tex/arrangement.py` stores a number's layout the same way).
"""

from __future__ import annotations

from collections.abc import Mapping
from functools import cmp_to_key
import math

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.geometry import Line
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.values import as_point, fold, is_expr
from palladion.tex.matrix import KeyedGroup
from palladion.theme.constants import DOWN, LEFT, RIGHT, UP

from .areas import Area
from .instants import Instants, Unknown

LEADERS = "moved", "always", "never"
_PAD = .06  # between a mark and its leader, and between the leader and its label
_NEAR = 1e-3  # levels closer than this are one level


# -- the rule ----------------------------------------------------------------------------

def stacked(sizes, gap):
    """Each label's centre when they are stacked from 0, `gap` apart, and the stack's length."""
    offsets, cursor = [], 0.
    for size in sizes:
        offsets.append(cursor + size / 2)
        cursor += size + gap
    return offsets, cursor - gap


def apart(levels, offsets, low=0., slack=math.inf):
    """The best places for numbers. `offsets` is the stack's (`stacked`), `low` where the space
    begins and `slack` what it has beyond the stack. With no limit, `slack` is infinite."""
    blocks = []
    for level, offset in zip(levels, offsets, strict=True):
        total, count = level - offset - low, 1
        while blocks and blocks[-1][0] / blocks[-1][1] > total / count:
            previous, n = blocks.pop()
            total, count = total + previous, count + n
        blocks.append((total, count))
    first = 0. if math.isfinite(slack) else -math.inf
    shifts = (min(slack, max(first, total / n)) for total, n in blocks for _ in range(n))
    return [offset + shift + low for offset, shift in zip(offsets, shifts, strict=True)]


def apart_live(sums, offsets, low=0., slack=math.inf):
    """The best places for expressions. `sums[k]` is the sum of `level - offset - low` over the
    first k labels, so `sums` has one entry more than there are labels."""
    n = len(offsets)
    best = [None] * n
    for a in range(n):
        least = None
        for i in reversed(range(a, n)):  # the smallest mean from a to any b >= i
            mean = (sums[i + 1] - sums[a]) / (i + 1. - a)
            least = mean if least is None else X.minimum(mean, least)
            best[i] = least if best[i] is None else X.maximum(best[i], least)
    if math.isfinite(slack):
        best = [X.minimum(X.maximum(b, 0.), slack) for b in best]
    return [offset + b + low for offset, b in zip(offsets, best)]


# -- the column ---------------------------------------------------------------------------

class LabelColumn(KeyedGroup):
    """Labels in a column beside their marks, kept apart, each level with its mark or as near
    as there is room, with a leader where it had to move.

        ends = P.LabelColumn({dot_a: P.Text("wind"), dot_b: P.Text("coal")}, side=P.RIGHT)
        scene.play(P.FadeIn(ends))                    # the whole column
        scene.play(P.FadeIn(dot_a, ends[dot_a]))      # or one label with its leader

    `labels` maps marks to labels, or is a list of `(mark, label)` pairs. A mark is an object
    or a point `(x, y)`, whose numbers may be expressions (a point from `ax.c2p` is an array,
    which cannot key a dict: use pairs). A label is any object made of text, equations,
    numbers and shapes; a number may follow a value.

    `side` is where the labels stand: `RIGHT` or `LEFT` of the marks, each at its mark's
    height; `UP` or `DOWN` of them, each at its mark's x (marks on a number line).

    `within` is the area the labels stay in. They stand along its edge nearest the marks, or
    further in where a mark comes closer than `buff`. Labels that cannot fit stop the build.
    Without it the labels stand `buff` beyond the outermost mark and nothing bounds them.

    The labels follow their marks at every instant and never jump. They keep one order: the
    marks' own when the labels are first on screen; marks that coincide there take the order
    in which they part, or the given order, first on top (or leftmost). Marks that change
    places while their labels show stop the build; `crossing=True` allows it, and their
    leaders then cross.

    `gap` is the least space between two labels. `leaders` is `"moved"` (every label gets one
    as soon as any label leaves its mark's level, so a column has all or none), `"always"` or
    `"never"`; `leader_style` gives `Line`'s style, the label's own colour by default.

    `column[mark]` (or `column[label]`) is one label with its leader, to show, fade or dim
    together; its `.label` and `.leader` are the two. A label holds its place while hidden, so
    nothing moves when it arrives. Place the plot and its marks first and make the column last.
    """

    def __init__(self, labels, side=RIGHT, *, within: Area | None = None, gap: float = .12, buff: float = .5,
                 leaders: str = "moved", crossing: bool = False, leader_style: dict | None = None,
                 key: str | None = None):
        super().__init__(key=key)
        self._plan = plan = _Plan(_pairs(labels), side, within, gap, buff, leaders, crossing)
        rows = plan.build(dict(leader_style or {}), self.child_key)
        self.add(*rows)
        for h in (h for row in rows for h in row):
            # The column itself may never be on the scene, only its rows or a bare label.
            h._column_plan = plan
            if getattr(h, "_settle_form", None) is None:
                h._settle_form = _settle

    def __getitem__(self, which):
        if isinstance(which, (int, np.integer, slice)):
            return super().__getitem__(which)
        return self._submobjects[self._plan.find(which)]


class _Row(VGroup):
    """One label with its leader; `leader` is None where the column draws none."""

    def __init__(self, label, leader):
        self.label, self.leader = label, leader
        super().__init__(*(h for h in (leader, label) if h is not None))


def _pairs(labels) -> list:
    if isinstance(labels, Mapping):
        labels = labels.items()
    pairs = []
    for pair in labels:
        if not isinstance(pair, (tuple, list)) or len(pair) != 2:
            raise TypeError(f"LabelColumn takes {{mark: label}} or (mark, label) pairs, not {pair!r}")
        pairs.append(tuple(pair))
    if not pairs:
        raise ValueError("LabelColumn needs at least one label")
    seen = set()
    for mark, label in pairs:
        if not isinstance(label, Mobject) or is_view(label):
            hint = f": write P.Text({label!r})" if isinstance(label, str) else ""
            raise TypeError(f"a label is an object, not {label!r}{hint}")
        if id(label) in seen:
            raise ValueError(f"LabelColumn has {_named(label)} for two marks: give each mark its own label, "
                             "a copy() of it")
        seen.add(id(label))
    return pairs


class _Mark:
    """What the column reads of a mark: its level along the column and how far out it reaches."""

    def __init__(self, mark, axis: int, out: int, sign: float, side):
        self.mark, self._at = mark, (axis, out, sign, side)
        if isinstance(mark, Mobject):
            if is_view(mark):
                raise TypeError(f"a mark is the object itself, not a view of it ({mark!r}): the column follows it")
            view = mark.live
            self.live = self._read(view)
        else:
            if isinstance(mark, (X.Expr, float, int, np.number)):
                raise TypeError(f"a mark is an object or a point (x, y), not the level {mark!r} alone: the leader "
                                "starts at the point")
            p = as_point(mark, "a mark")
            self.live = fold(p[axis]), fold(sign * p[out])
            for v in self.live:
                if not is_expr(v) and not math.isfinite(v):
                    raise ValueError(f"a mark's numbers must be finite, not {mark!r}")
        self.reads = self.live

    def _read(self, handle) -> tuple:
        axis, out, sign, side = self._at
        return fold(handle.get_center()[axis]), fold(sign * handle.get_critical_point(side)[out])

    def base(self) -> tuple:
        """The same two as authored, whatever animations move the mark."""
        from palladion.mobject import plain_reads

        with plain_reads.Off():
            return self._read(self.mark)

    def moved_by(self, item) -> bool:
        """Whether an animation moves the mark along with whatever else it moves."""
        from palladion.mobject.handle import family_nodes

        if not isinstance(self.mark, Mobject) or not hasattr(item, "subjects"):
            return False
        moved = {id(n) for n in item.subjects()}
        return all(id(n) in moved for n in family_nodes([self.mark], "LabelColumn"))

    def moves_to_stay(self, compiler) -> bool:
        """Whether something on the timeline puts the mark elsewhere. A fade that slides it in
        or an `Indicate` does not: the labels do not follow those, which end where they began."""
        from palladion.core import Flex, Grid
        from palladion.mobject.handle import family_nodes

        nodes = {id(n): n for n in family_nodes([self.mark], "LabelColumn")}
        for n in list(nodes.values()):
            while (n := n.parent) is not None:
                nodes[id(n)] = n
        for n in nodes.values():
            if n.avoid is not None or isinstance(n, (Flex, Grid)):
                return True
            for prop in ("translation", "rotation", "angle", "scale", "geometry", "trim_start", "trim_end",
                         "dash_offset"):
                if hasattr(type(n), prop) and n.clips(prop):
                    if not compiler.recorded(n, prop) or not all(map(_returns, compiler.writers(n, prop))):
                        return True
        return any(_replaced(compiler, e.owner) for v in self.live if is_expr(v) for e in X.leaves(v)
                   if e.op == X.Op.Read)


class _Plan:
    """One column's marks, labels, stores and checks. Its copies share it: a copied label goes
    on following the same marks."""

    def __init__(self, pairs, side, within, gap, buff, leaders, crossing):
        self.site = call_site()
        side = np.asarray(side, dtype=float)
        k = next((i for i, d in enumerate((RIGHT, LEFT, UP, DOWN)) if np.array_equal(side, d)), None)
        if k is None:
            raise ValueError(f"side is RIGHT, LEFT, UP or DOWN, not {tuple(side)}")
        self.side, self.out, self.axis = side, k // 2, 1 - k // 2
        self.sign = 1. if k % 2 == 0 else -1.
        if within is not None and not isinstance(within, Area):
            raise TypeError(f"within= is an area, page.area(\"name\") of a Grid, not {within!r}")
        if leaders not in LEADERS:
            raise ValueError(f"leaders is one of {', '.join(map(repr, LEADERS))}, not {leaders!r}")
        for name, v in (("gap", gap), ("buff", buff)):
            if not math.isfinite(v) or v < 0:
                raise ValueError(f"{name} is a distance in scene units, not {v!r}")
        self.within, self.gap, self.buff = within, float(gap), float(buff)
        self.leaders, self.crossing = leaders, bool(crossing)
        self.marks = [_Mark(m, self.axis, self.out, self.sign, side) for m, _ in pairs]
        self.labels = [label for _, label in pairs]
        self.lines: list = []
        self.sizes = [_extent(label, self.axis) for label in self.labels]
        self.widest = max(_extent(label, self.out) for label in self.labels)
        self.low, self.slack = self._room()

    def __deepcopy__(self, memo):
        return self

    def find(self, which) -> int:
        for k, (m, label) in enumerate(zip(self.marks, self.labels)):
            if which is m.mark or which is label:
                return k
        for k, m in enumerate(self.marks):
            if isinstance(which, tuple) and isinstance(m.mark, tuple) and len(which) == len(m.mark) and \
                    all(a is b or (not is_expr(a) and not is_expr(b) and a == b) for a, b in zip(which, m.mark)):
                return k
        raise KeyError(f"{which!r} is neither a mark nor a label of this column")

    # -- room --------------------------------------------------------------------------
    def _room(self) -> tuple[float, float]:
        area = self.within
        if area is None:
            return 0., math.inf
        spans = (area.x0, area.x1), (area.y0, area.y1)
        what = ("width", "height")
        where = f"the area {area.name!r}" if area.name else "the area"
        low, high = spans[self.axis]
        need = stacked(self.sizes, self.gap)[1]
        if need > high - low + 1e-9:
            bare = sum(self.sizes)
            n = len(self.labels)
            fits = max(0., (high - low - bare) / (n - 1)) if n > 1 and bare <= high - low else None
            tighter = "smaller type" if fits is None else f"gap={math.floor(fits * 100 + 1e-6) / 100:g}, smaller type"
            raise ValueError(f"LabelColumn: {n} label{'s' if n > 1 else ''} with a gap of {self.gap:g} need a "
                             f"{what[self.axis]} of {need:.2f} and {where} has {high - low:.2f}, "
                             f"{need - high + low:.2f} too little. Give fewer labels, {tighter} or a larger area")
        near, far = spans[self.out]
        if self.widest > far - near + 1e-9:
            k = max(range(len(self.labels)), key=lambda i: _extent(self.labels[i], self.out))
            raise ValueError(f"LabelColumn: {_named(self.labels[k])} has a {what[self.out]} of {self.widest:.2f} and "
                             f"{where} has {far - near:.2f}. Give smaller type, shorter words or a larger area")
        return low, max(0., high - low - need)

    # -- the places --------------------------------------------------------------------
    def build(self, style: dict, child_key) -> list:
        n = len(self.marks)
        self.fixed = not any(is_expr(v) for m in self.marks for v in m.live)
        self.order = self._ordered([0], [[_start(m)] for m in self.marks], [(0, 0)] * n)
        if self.fixed:
            levels = [m.live[0] for m in self.marks]
            places = self.places(levels)
            edge = self._edge([m.live[1] for m in self.marks])
            need = self._need(levels, places)
        else:
            # Stores: each mark's level and reach, the running sums, the edge the labels stand
            # on, and the places, two to a tracker.
            self._marks = [Tracker(label="mark") for _ in self.marks]
            self._sums = [Tracker(label="sums") for _ in range((n + 1) // 2)]
            self._line = Tracker(label="edge")
            self._places = [Tracker(label="places") for _ in range((n + 1) // 2)]
            self._wire()
            levels = [t.read("value", 0) for t in self._marks]
            places = [self._places[k // 2].read("value", k % 2) for k in range(n)]
            edge, need = (self._line.read("value", i) for i in range(2))
        rows, self._set = [], []
        for k, (mark, label) in enumerate(zip(self.marks, self.labels)):
            label.move_to(self._point(edge, places[k]), aligned_edge=-self.side)
            reach = mark.live[1] if self.fixed else self._marks[k].read("value", 1)
            line = self._leader(k, style, child_key, reach, levels[k], edge, places[k], need)
            self.lines.append(line)
            rows.append(_Row(label, line))
            self._set.append([(h.node, h.node.base("translation")) for h in rows[-1].get_family()
                              if h.node is not None])
        return rows

    def _point(self, out, along):
        p = [0., 0., 0.]
        p[self.out], p[self.axis] = self.sign * out, along
        return as_point(p)

    def places(self, levels) -> list:
        """The labels' places for one set of levels, both in the given order of the marks."""
        offsets, _ = stacked([self.sizes[k] for k in self.order], self.gap)
        out = [0.] * len(levels)
        for k, y in zip(self.order, apart([levels[k] for k in self.order], offsets, self.low, self.slack)):
            out[k] = y
        return out

    def _edge(self, reaches):
        out = reaches[0]
        for r in reaches[1:]:
            out = X.maximum(out, r)
        out = out + self.buff
        if (a := self.within) is not None:
            near, far = ((a.x0, a.x1), (a.y0, a.y1))[self.out] if self.sign > 0 else \
                ((-a.x1, -a.x0), (-a.y1, -a.y0))[self.out]
            out = X.minimum(X.maximum(out, near), far - self.widest)
        return fold(out)

    def _wire(self) -> None:
        """What the stores hold, for the order and the reads the column has now."""
        for t, m in zip(self._marks, self.marks):
            t.value = m.reads
        self._line.value = (self._edge([t.read("value", 1) for t in self._marks]),
                            self._need([t.read("value", 0) for t in self._marks],
                                       [self._places[k // 2].read("value", k % 2) for k in range(len(self.marks))]))
        offsets, _ = stacked([self.sizes[k] for k in self.order], self.gap)
        sums = [0.]
        for j, t in enumerate(self._sums):
            total, pair = sums[-1], []
            for k, offset in zip(self.order[2 * j:2 * j + 2], offsets[2 * j:2 * j + 2]):
                total = total + self._marks[k].read("value", 0) - offset - self.low
                pair.append(total)
            t.value = (*pair, 0.)[:2]
            sums += [t.read("value", i) for i in range(len(pair))]
        places = [0.] * len(self.order)
        for k, y in zip(self.order, apart_live(sums, offsets, self.low, self.slack)):
            places[k] = y
        for j, t in enumerate(self._places):
            t.value = (*places[2 * j:2 * j + 2], 0.)[:2]

    def _leader(self, k, style, child_key, reach, level, edge, place, need):
        if self.leaders == "never":
            return None
        shown = 1. if self.leaders == "always" else need
        if not is_expr(shown):
            if shown < .5:
                return None
            shown = 1.  # nothing moves it, so it does not rest half faded
        # Its start is its node's place and its shape is relative to it, so an animation that
        # moves it, a slide in or a move with the whole plot, is one shift, as a label's is.
        a, b = self._point(reach + _PAD, level), self._point(edge - _PAD, place)
        line = Line((0., 0., 0.), as_point(list(b - a)), **{
            "color": _color(self.labels[k]), "stroke_width": 1.5, "stroke_opacity": .6,
            "key": child_key(f"leader.{k}"), **style})
        line.shift(a)
        line.node.opacity = shown
        return line

    def _need(self, levels, places):
        """How much of the leaders shows: none while each label is within a fifth of its size
        of its mark's level, all once one label is beside its mark's level."""
        moved = 0.
        for level, place, size in zip(levels, places, self.sizes):
            off = place - level
            moved = X.maximum(moved, X.maximum(off, -off) / size)
        u = X.minimum(X.maximum((moved - .2) / .3, 0.), 1.)
        return fold(u * u * (3. - 2. * u))

    # -- at the compile ----------------------------------------------------------------
    def settle(self, compiler) -> None:
        """Checks the column against the finished timeline and settles its order. The stores
        go back to what they were when the compile is done, so this writes them each time.

        A mark Python cannot place at some frame (moving text, whose outline the build makes;
        a spring; a place in a layout) is left out of the check there: its label still keeps
        its order and its distance, and a change of places goes unreported."""
        who = f"LabelColumn (made at {self.site[0]}:{self.site[1]})"
        film = _Film(compiler)
        self._refuse_moves(compiler, who)
        shown = [film.window(label) for label in self.labels]
        for m in self.marks:
            m.reads = m.live
            if isinstance(m.mark, Mobject) and not m.moves_to_stay(compiler):
                try:
                    m.reads = m.base()
                except (DiagnosticError, NotImplementedError, TypeError, ValueError):
                    pass  # Python cannot read it: the engine does
        frames, levels = film.sample([m.reads[0] for m in self.marks], shown)
        self.order = self._ordered(frames, levels, shown)
        if not self.crossing:
            self._refuse_crossing(frames, levels, shown, film, who)
        self._refuse_bare(frames, levels, shown, film, who)
        if not self.fixed:
            compiler.core.enroll(*self._marks, *self._sums, self._line, *self._places)
            self._wire()

    def _ordered(self, frames, levels, shown) -> list:
        """The marks from the lowest (or leftmost): by the first instant at which two of them
        stand apart while both labels show, else as given, the first on top (or leftmost)."""
        first = -1 if self.axis else 1

        def compare(i, j):
            for f, a, b in zip(frames, levels[i], levels[j]):
                if a is not None and b is not None and abs(a - b) > _NEAR and _both(shown[i], shown[j], f):
                    return -1 if a < b else 1
            return first * (i - j)

        return sorted(range(len(levels)), key=cmp_to_key(compare))

    def _refuse_crossing(self, frames, levels, shown, film, who) -> None:
        met = [(f, i, j) for p, i in enumerate(self.order) for j in self.order[p + 1:]
               for f, a, b in zip(frames, levels[i], levels[j])
               if a is not None and b is not None and a - b > _NEAR and _both(shown[i], shown[j], f)]
        if met:
            f, i, j = min(met)
            raise ValueError(f"{who}: the marks of {_named(self.labels[i])} and {_named(self.labels[j])} have changed "
                             f"places by {f / film.fps:.2f} s, and a column keeps its labels in one order. Pass "
                             "crossing=True to let their leaders cross, or show a new column after the change")

    def _refuse_bare(self, frames, levels, shown, film, who) -> None:
        """A label shown or removed on its own would leave its leader behind."""
        for k, (label, line) in enumerate(zip(self.labels, self.lines)):
            if line is None or shown[k] is None:
                continue
            on, off = film.changes(label)
            line_on, line_off = film.changes(line)
            what = "shown" if not line_on else "removed" if off and not line_off else None
            if what is None or self._stays_level(frames, levels, shown[k]):
                continue
            verb = "FadeIn" if what == "shown" else "FadeOut"
            raise ValueError(f"{who}: {_named(label)} is {what} without its leader. Write {verb}(column[mark]) in "
                             f"place of {verb}(label): it is the label with its leader (column[mark].leader alone is the "
                             "leader). A column with leaders=\"never\" draws none")

    def _stays_level(self, frames, levels, window) -> bool:
        if self.leaders == "always":
            return False
        for n, f in enumerate(frames):
            if window[0] <= f <= window[1]:
                now = [row[n] for row in levels]
                if None in now or any(abs(p - y) > .2 * size for p, y, size in zip(self.places(now), now, self.sizes)):
                    return False
        return True

    def _refuse_moves(self, compiler, who) -> None:
        for mark, label, nodes in zip(self.marks, self.labels, self._set):
            for node, was in nodes:
                if not all(a is b or not is_expr(a) and not is_expr(b) and abs(a - b) < 1e-9
                           for a, b in zip(node.base("translation"), was, strict=True)):
                    raise ValueError(f"{who}: {_named(label)} was moved after the column was made. The column places "
                                     "its labels: place the plot and its marks first and make the column last")
                for prop in ("translation", "rotation", "angle", "scale"):
                    for w in compiler.writers(node, prop):
                        if _returns(w):
                            continue  # it ends where the column has the label
                        if prop == "translation" and self.within is None and mark.moved_by(w):
                            continue
                        why = "The column stays in its area" if self.within is not None else \
                            "The labels follow their marks, at their own size"
                        raise ValueError(f"{who}: {type(w).__name__} at {w.site[0]}:{w.site[1]} moves, turns or scales "
                                         f"{_named(label)}. {why}: animate the marks and leave the column out, and "
                                         "the labels go with them")


def _returns(item) -> bool:
    """Whether an animation leaves what it acts on where it was: a fade, a reveal, a call for
    attention."""
    from palladion.animation.creation import _Prepared
    from palladion.animation.fading import _Fade
    from palladion.animation.growing import GrowFromPoint
    from palladion.animation.indication import Indicate, Wiggle

    return isinstance(item, (_Fade, GrowFromPoint, _Prepared, Indicate, Wiggle))


def _both(a, b, frame) -> bool:
    """Whether two labels show at the frame; one that never shows does not decide."""
    return all(w is None or w[0] <= frame <= w[1] for w in (a, b))


class _Film:
    """What a check asks of the finished timeline: when an object shows, and where marks are."""

    def __init__(self, compiler):
        self.compiler, self.fps = compiler, FLICKS_PER_SECOND / compiler.core.frame
        self.items = compiler.__dict__.get("items", ())
        self.present = compiler.__dict__.get("present")
        if self.present is None:  # a still scene
            self.present = compiler._present_now()
        self.end = max((s[1] for s in map(self.frames, self.items) if s is not None), default=0)

    def frames(self, x) -> tuple[int, int] | None:
        """The frames of an item or an interval; None where nothing here solves the timing."""
        from palladion.animation.bake import _frames
        from palladion.animation.updaters import UpdaterRefused
        from palladion.timeline.solve import NoSolverAnswered, SolverMissing

        try:
            return _frames(self.compiler, x, "a label column")
        except (UpdaterRefused, SolverMissing, NoSolverAnswered):
            return None

    def changes(self, handle) -> tuple[list, list]:
        """The first frames it comes on at, and the last frames it goes off at."""
        from palladion.mobject.handle import family_nodes
        from palladion.timeline.composition import AnimationGroup

        mine = {id(n) for n in family_nodes([handle], "LabelColumn")}

        def holds(handles) -> bool:
            return any(id(n) in mine for n in family_nodes(list(handles), "LabelColumn"))

        on, off = [0] if mine & self.present else [], []
        for item in self.items:
            if not hasattr(item, "introduces") or isinstance(item, AnimationGroup):
                continue
            starts = holds([*item.introduces(), *(h for h, _ in item.replaces())])
            ends = holds(h for h, _ in item.introduces_at_end())
            gone = holds([*item.removes(), *(h for _, h in item.replaces() if h is not None)])
            if starts or ends or gone:
                first, last = self.frames(item) or (0, self.end)
                on += [first] * starts + [last] * ends
                off += [last] * gone
        return on, off

    def window(self, handle) -> tuple[int, int] | None:
        on, off = self.changes(handle)
        if not on:
            return None
        return min(on), max(off) if off and max(off) > max(on) else self.end

    def sample(self, values, shown) -> tuple[list, list]:
        """The frames looked at while a label shows, and each value there (None where Python
        cannot tell): where labels come and go, both ends of every clip the values rest on,
        and frames between, 12 to a stretch (120 where a value reads the time itself)."""
        book = Instants(self.frames, self.fps, lambda read: _replaced(self.compiler, read))
        windows = [w for w in shown if w is not None] or [(0, self.end)]
        first, last = min(w[0] for w in windows), max(w[1] for w in windows)
        table: dict[int, list] = {}

        def look(frames) -> None:
            for f in frames:
                if f not in table:
                    table[f] = [_number(book, v, f) for v in values]

        look(f for w in windows for f in w)
        while more := {c for c in book.cuts if first < c < last} - table.keys():
            look(more)
        cuts = sorted(table)
        if len(book.cuts) or book.timed:
            for a, b in zip(cuts, cuts[1:]):
                n = 120 if book.timed else 12
                look({a + round((b - a) * k / n) for k in range(1, n)})
        frames = sorted(table)
        return frames, [list(row) for row in zip(*(table[f] for f in frames))]


def _number(book, value, frame):
    try:
        return book.number(value, frame)
    except (Unknown, ArithmeticError, RecursionError):
        return None


def _start(mark):
    """A mark's level as authored, where Python can tell it: the order until the compile."""
    try:
        level = mark.base()[0] if isinstance(mark.mark, Mobject) else mark.live[0]
    except (DiagnosticError, NotImplementedError, TypeError, ValueError):
        return None
    return _number(Instants(lambda interval: None, 1.), level, 0)


def _replaced(compiler, read) -> bool:
    """Whether a morph on the timeline draws something else for what a live box reads."""
    lens = compiler.__dict__.get("lens")
    return lens is not None and len(list(lens.box_drawings(read))) > 1


def _extent(label, dim: int) -> float:
    """A label's size along x (0) or y (1), a number that follows a value taken at the widest
    its `value_range` allows."""
    from palladion.tex.numbers import DecimalNumber

    size = fold(label.length_over_dim(dim))
    if is_expr(size):
        size = _number(Instants(lambda interval: None, 1.), size, 0)
    if size is None or not math.isfinite(size) or size <= 0:
        raise ValueError(f"LabelColumn cannot measure {_named(label)}: give a label with ink, and a number whose "
                         "value is known at the start")
    if dim == 0:
        for h in label.get_family():
            if isinstance(h, DecimalNumber) and h.value_tracker is not None and h.value_range is not None:
                now = _number(Instants(lambda interval: None, 1.), h.get_value(), 0)
                if now is not None:
                    long = max(len(h._get_num_string(v)) for v in h.value_range)
                    size += h.width * max(0., long / len(h._get_num_string(now)) - 1.)
    return float(size)


def _named(label) -> str:
    words = getattr(label, "text", None) or getattr(label, "tex_string", None)
    return f"the label {words!r}" if isinstance(words, str) else f"the label {label!r}"


def _color(label):
    inked = label.family_members_with_points()
    return (inked[0] if inked else label).get_color()


def _settle(compiler) -> None:
    """Every reached label and leader asks for this; each column is settled once."""
    if vars(compiler).get("_columns_settled"):
        return
    compiler._columns_settled = True
    plans = [vars(h).get("_column_plan") for h in compiler._declaring_handles()]
    for plan in {id(p): p for p in plans if p is not None}.values():
        plan.settle(compiler)


__all__ = ["LabelColumn"]
