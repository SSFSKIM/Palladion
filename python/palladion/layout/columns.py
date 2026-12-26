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

import copy
import math
from collections.abc import Mapping

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Tracker
from palladion.expr import call_site
from palladion.geometry import Line
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup
from palladion.mobject.copying import in_copy
from palladion.mobject.frame import frame_of, is_live, matmul3
from palladion.mobject.handle import Mobject, family_nodes, is_view
from palladion.mobject.in_frame import goes_with
from palladion.mobject.membership import owner_of, scene_linear
from palladion.mobject.plain_reads import placing
from palladion.mobject.values import as_point, fold, is_expr
from palladion.tex.matrix import KeyedGroup
from palladion.tex.numbers import DecimalNumber
from palladion.theme.constants import DOWN, LEFT, RIGHT, UP

from .areas import Area
from .ink import Reads, Unread
from .turns import during, layers, share, turns

LEADERS = "moved", "always", "never"
_PAD = .06  # between a mark and its leader, and between the leader and its label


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
    numbers and shapes. A number may follow a value: it keeps the edge beside its mark as it
    grows, and says how far it goes, `P.DecimalNumber(v.value, value_range=(0, 100))`, so
    that its room is kept.

    `side` is where the labels stand: `RIGHT` or `LEFT` of the marks, each at its mark's
    height; `UP` or `DOWN` of them, each at its mark's x (marks on a number line).

    `within` is the area the labels stay in. They stand along its edge nearest the marks, or
    further in where a mark comes closer than `buff`. Labels that cannot fit stop the build;
    only a mark that moves too close pushes them out of the area, rather than under itself.
    Without it the labels stand `buff` beyond the outermost mark and nothing bounds them.

    The labels follow their marks at every instant and never jump: move the marks, not the
    column. (`P.VGroup(plot, *marks, column).animate.shift(...)`, one shift of all the marks
    and the whole column, works too, and takes the area along.) They stand in their marks'
    order: where two marks change places, so do their labels, passing each other in half a
    second. Marks at one level have the order they come to when they part, and the given one,
    first on top (or leftmost), where they never do. Where the way of a mark is not known before
    the film is drawn (an updater moves it, a morph makes it another thing), the labels keep the
    order they were first shown in.

    `gap` is the least space between two labels. `leaders` is `"moved"`, `"always"` or `"never"`.
    With `"moved"` a column has all of them or none: they fade in as some label comes to stand
    from a fifth to half of its own height (its width, above or below the marks) away from its
    mark's level, and a column that does not move has them from a third. For a smaller step, where
    it could be read as another mark's, ask for `"always"`. `leader_style` gives `Line`'s style,
    the label's own colour by default.

    `column[mark]` (or `column[label]`) is one label with its leader, to show, fade or dim
    together; its `.label` and `.leader` are the two. A label holds its place while hidden, so
    nothing moves when it arrives. Place the plot and its marks first and make the column last.
    """

    def __init__(self, labels, side=RIGHT, *, within: Area | None = None, gap: float = .12, buff: float = .5,
                 leaders: str = "moved", leader_style: dict | None = None, key: str | None = None):
        super().__init__(key=key)
        self._plan = _Plan(_pairs(labels), side, within, gap, buff, leaders)
        self.add(*self._plan.build(dict(leader_style or {}), self.child_key))
        goes_with(self, *(m.mark for m in self._plan.marks if isinstance(m.mark, Mobject)))

    def __getitem__(self, which):
        if isinstance(which, (int, np.integer, slice)):
            return super().__getitem__(which)
        for row in self:
            if row.label is which:
                return row
        return self._submobjects[self._plan.find(which)]


class _Row(VGroup):
    """One label with its leader; `leader` is None where the column draws none."""

    def __init__(self, plan, label, leader):
        self._plan, self.label, self.leader = plan, label, leader
        super().__init__(*(h for h in (leader, label) if h is not None))
        for h in self:
            # A label may be shown without its row. A copy of it checks its own places.
            h._column_places = plan, [(m, _stands(m)) for m in h.get_family() if m.node is not None], [
                n for n in _numbers(h) if n.value_tracker is not None]
            if getattr(h, "_settle_form", None) is None:
                h._settle_form = _settle

    def _taken_with(self) -> list:
        """Asked as a play takes the row, before the play moves anything: the marks can still
        be read where they are at that line."""
        item = vars(self).get("_taken_by")
        if self._plan.first is None and item is not None and "_play_site" in vars(item):
            self._plan.first = self._plan.levels_now(self) or ()
        return super()._taken_with()

    def _declare_live(self, compiler) -> None:
        _follow_shifts(compiler)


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
        for n in _numbers(label):
            if n.value_tracker is not None and n.value_range is None:
                raise ValueError(f"LabelColumn: {_named(label)} holds a number that changes, and the column keeps room "
                                 "for the widest it can be: say how far it goes, P.DecimalNumber(value, "
                                 "value_range=(low, high))")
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

    def in_copy(self, memo):
        """The mark of a copy's labels: this one, or where it is copied, or reads a value that is, the copy's."""
        moved = isinstance(self.mark, Mobject) and id(self.mark) in memo
        live = in_copy(self.live, memo)
        if not moved and live is self.live:
            return self
        new = copy.copy(self)
        new.mark = memo[id(self.mark)] if moved else self.mark if isinstance(self.mark, Mobject) else in_copy(self.mark, memo)
        new.live = new.reads = live
        return new

    def _read(self, handle) -> tuple:
        axis, out, sign, side = self._at
        return fold(handle.get_center()[axis]), fold(sign * handle.get_critical_point(side)[out])

    def base(self) -> tuple:
        """The same two as authored, whatever animations move the mark."""
        from palladion.mobject import plain_reads

        with plain_reads.Off():
            return self._read(self.mark)

    def level_now(self):
        """The level at the script's line: what a plain read there answers."""
        return self._read(self.mark)[0] if isinstance(self.mark, Mobject) else self.live[0]

    def moves_to_stay(self, compiler, reads: Reads) -> bool:
        """Whether something on the timeline puts the mark elsewhere, or changes its shape through
        the values it is drawn by. A fade that slides it in or an `Indicate` does not: the labels
        do not follow those, which end where they began."""
        from palladion.core import Flex, Grid

        nodes = {id(n): n for n in family_nodes([self.mark], "LabelColumn")}
        for n in list(nodes.values()):
            while (n := n.parent) is not None:
                nodes[id(n)] = n
        if any(_reshaped(h, reads) for h in self.mark.get_family()):
            return True
        for n in nodes.values():
            if n.avoid is not None or isinstance(n, (Flex, Grid)):
                return True
            for prop in (*PLACING, "geometry", "trim_start", "trim_end",
                         "dash_offset"):
                if hasattr(type(n), prop) and (n.clips(prop) or compiler.writers(n, prop)):
                    if not compiler.recorded(n, prop) or not all(map(_returns, compiler.writers(n, prop))):
                        return True
        return any(_replaced(compiler, e.owner) for v in self.live if is_expr(v) for e in X.leaves(v)
                   if e.op == X.Op.Read)


class _Plan:
    """One column's marks, labels, stores and checks, which its copies share: a copied label
    goes on following the same marks, unless they are copied with it."""

    def __init__(self, pairs, side, within, gap, buff, leaders):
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
        self.within, self.gap, self.buff, self.leaders = within, float(gap), float(buff), leaders
        self.marks = [_Mark(m, self.axis, self.out, self.sign, side) for m, _ in pairs]
        self.labels = [label for _, label in pairs]
        self.live = [n for label in self.labels for n in _numbers(label) if n.value_tracker is not None]
        self.first = None  # the marks' levels when the labels first show (() where they are not known)
        self.sizes = [_extent(label, self.axis) for label in self.labels]
        self.widest = max(_extent(label, self.out) for label in self.labels)
        self.low, self.slack = self._room()
        self._check_lane([m.live[1] for m in self.marks if not isinstance(m.mark, Mobject)], "LabelColumn")

    def in_copy(self, memo):
        marks = [m.in_copy(memo) for m in self.marks]
        if all(a is b for a, b in zip(marks, self.marks)):
            return self
        new = copy.copy(self)
        new.marks, new.first = marks, None
        new.labels, new.live = ([memo.get(id(h), h) for h in held] for held in (self.labels, self.live))
        if not self.fixed:
            stores = {id(t): Tracker(label=t.label) for t in (*self._marks, *self._sums, self._line, *self._places, self._gone)}
            memo.update(stores)
            new._marks, new._sums, new._places = ([stores[id(t)] for t in ts] for ts in (self._marks, self._sums, self._places))
            new._line, new._gone = stores[id(self._line)], stores[id(self._gone)]
            new._wire()
        return new

    def find(self, which) -> int:
        for k, (m, label) in enumerate(zip(self.marks, self.labels)):
            if which is m.mark or which is label:
                return k
        for k, m in enumerate(self.marks):
            if isinstance(which, tuple) and isinstance(m.mark, tuple) and len(which) == len(m.mark) and \
                    all(_same(a, b) for a, b in zip(which, m.mark)):
                return k
        raise KeyError(f"{which!r} is neither a mark nor a label of this column")

    # -- room --------------------------------------------------------------------------
    def _room(self) -> tuple[float, float]:
        area = self.within
        if area is None:
            return 0., math.inf
        spans = (area.x0, area.x1), (area.y0, area.y1)
        what = ("width", "height")
        where = _where(area)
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

    def _check_lane(self, reaches, who: str) -> None:
        """Refuses labels that would stand past their area, beside marks that do not move."""
        reaches = [r for r in reaches if not is_expr(r)]
        if self.within is None or not reaches:
            return
        reach, far = max(reaches), self._lane()[1]
        over = reach + self.buff + self.widest - far
        if over > 1e-9:
            what = ("width", "height")[self.out]
            raise ValueError(f"{who}: {_where(self.within)} is {over:.2f} too {('narrow', 'short')[self.out]} beside the "
                             f"marks: one reaches {'xy'[self.out]}={self.sign * reach:.2f}, and the labels, with a {what} "
                             f"of {self.widest:.2f}, stand {self.buff:g} from it (buff). Give smaller type, a smaller buff "
                             "or an area further from the marks")

    def _lane(self) -> tuple[float, float]:
        """The area's near and far edge, counted outward."""
        a = self.within
        low, high = ((a.x0, a.x1), (a.y0, a.y1))[self.out]
        return (low, high) if self.sign > 0 else (-high, -low)

    # -- the order ---------------------------------------------------------------------
    def levels_now(self, row=None) -> list | None:
        """The marks' levels at the script's line, as a read there answers them; None where one
        of them has no answer. `row` is the row being shown, whose line it is."""
        from palladion.mobject import plain_reads
        from palladion.plot.regions import at_base

        state = plain_reads.HOOK[0]
        if state is not None and row is not None:
            state._include([row])  # as this play is about to: the values the marks follow are then known
        out = []
        try:
            for m in self.marks:
                v = m.level_now()
                if is_expr(v):
                    v = at_base(v, "LabelColumn") if state is None else fold(state.resolve_controls((v,))[0])
                out.append(float(v))
        except (DiagnosticError, NotImplementedError, TypeError, ValueError):
            return None
        return out

    def _ordered(self, levels) -> list:
        """The labels from the lowest (or leftmost), those of marks at one level as given, the
        first on top (or leftmost); all as given where there are no levels."""
        given = list(range(len(self.marks)))[::-1 if self.axis else 1]
        return sorted(given, key=lambda k: round(levels[k], 6)) if levels else given

    # -- the places --------------------------------------------------------------------
    def build(self, style: dict, child_key) -> list:
        n = len(self.marks)
        self.fixed = not self.live and not any(is_expr(v) for m in self.marks for v in m.live)
        self.order = self._ordered(self.levels_now())
        if self.fixed:
            levels = [m.live[0] for m in self.marks]
            places = self.places(levels)
            edge = self._edge([m.live[1] for m in self.marks])
            need = self._need(levels, places)
        else:
            # Stores: each mark's level and reach, the running sums, the edge the labels stand
            # on, the places, two to a tracker, and how far the area went with the plot.
            self._marks = [Tracker(label="mark") for _ in self.marks]
            self._sums = [Tracker(label="sums") for _ in range((n + 1) // 2)]
            self._line = Tracker(label="edge")
            self._places = [Tracker(label="places") for _ in range((n + 1) // 2)]
            self._gone = Tracker(label="area")
            self._wire()
            levels = [t.read("value", 0) for t in self._marks]
            places = [self._places[k // 2].read("value", k % 2) for k in range(n)]
            edge, need = (self._line.read("value", i) for i in range(2))
        rows = []
        for k, (mark, label) in enumerate(zip(self.marks, self.labels)):
            label.move_to(self._point(edge, places[k]), aligned_edge=-self.side)
            reach = mark.live[1] if self.fixed else self._marks[k].read("value", 1)
            row = _Row(self, label, self._leader(k, style, child_key, reach, levels[k], edge, places[k], need))
            row._at_plot_point(mark.mark)
            rows.append(row)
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

    def _edge(self, reaches, gone=0.):
        """The edge the labels stand on, counted outward."""
        opacity = [getattr(m.mark, "_plot_opacity", None) for m in self.marks]
        if any(a is not None for a in opacity):
            # A point leaving the plot must not push every visible label
            # out with it. Relinquish its reach as it fades at the edge.
            back = reaches[0]
            for r in reaches[1:]:
                back = X.minimum(back, r)
            reaches = [r if a is None else r + (1. - a) * (back - r) for r, a in zip(reaches, opacity)]
        out = reaches[0]
        for r in reaches[1:]:
            out = X.maximum(out, r)
        out = out + self.buff
        return fold(out if self.within is None else X.maximum(out, self._lane()[0] + gone))

    def _wire(self, taken_along=False, found=()) -> None:
        """What the stores hold, for the order and the reads the column has now;
        `taken_along` where a shift takes the area along, `found` its orders where it has several (`_turns`)."""
        gone = [self._gone.read("value", i) for i in range(2)] if taken_along else (0., 0.)  # outward, along
        for t, m in zip(self._marks, self.marks):
            t.value = m.reads
        self._line.value = (self._edge([t.read("value", 1) for t in self._marks], gone[0]),
                            self._need([t.read("value", 0) for t in self._marks],
                                       [self._places[k // 2].read("value", k % 2) for k in range(len(self.marks))]))
        if len(found) > 1:
            places = self._places_in_turn(found, self.low + gone[1])
            for j, t in enumerate(self._places):
                t.value = (*places[2 * j:2 * j + 2], 0.)[:2]
            return
        offsets, _ = stacked([self.sizes[k] for k in self.order], self.gap)
        low, sums = self.low + gone[1], [0.]
        for j, t in enumerate(self._sums):
            total, pair = sums[-1], []
            for k, offset in zip(self.order[2 * j:2 * j + 2], offsets[2 * j:2 * j + 2]):
                total = total + self._marks[k].read("value", 0) - offset - low
                pair.append(total)
            t.value = (*pair, 0.)[:2]
            sums += [t.read("value", i) for i in range(len(pair))]
        places = [0.] * len(self.order)
        for k, y in zip(self.order, apart_live(sums, offsets, low, self.slack)):
            places[k] = y
        for j, t in enumerate(self._places):
            t.value = (*places[2 * j:2 * j + 2], 0.)[:2]

    def _places_in_turn(self, found, low) -> list:
        """The labels' places where they change order: those in each order, by how much of it there is at the
        instant. What each layer of orders needs is stored, as `_wire` does for the one."""
        levels, places = [t.read("value", 0) for t in self._marks], [0.] * len(self.marks)

        def store(values) -> list:
            out = []
            for j in range(0, len(values), 2):
                t = Tracker(label="places")
                t.value = (*values[j:j + 2], 0.)[:2]
                out += [t.read("value", i) for i in range(len(values[j:j + 2]))]
            return out

        for layer in layers(found):
            orders = [found[j].order for j in layer.turns]
            stacks = [stacked([self.sizes[k] for k in order], self.gap)[0] for order in orders]
            offsets = [during(list(v), layer.times) for v in zip(*stacks)]
            above = store([during([levels[order[i]] for order in orders], layer.times) - o - low
                           for i, o in enumerate(offsets)])
            sums = [0.]
            for v in above:
                sums += store([sums[-1] + v])
            at, (much,) = store(apart_live(sums, offsets, low, self.slack)), store([during([share(found, j) for j in layer.turns],
                                                                                          layer.times)])
            for k in range(len(places)):
                places[k] = places[k] + much * during([at[order.index(k)] for order in orders], layer.times)
        return places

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
        line.node.settled = True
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
    def settle(self, compiler, held) -> None:
        """Checks the column against the finished timeline, and gives it the marks' order and
        the reads it follows. `held` are the labels and leaders the scene reaches, a copy's
        among them. The stores go back to what they were when the compile is done, so this
        writes them each time."""
        who = f"LabelColumn (made at {self.site[0]}:{self.site[1]})"
        self._refuse_moves(compiler, held, who)
        reads = Reads(compiler)
        for m in self.marks:
            m.reads = m.live
            if isinstance(m.mark, Mobject) and not m.moves_to_stay(compiler, reads):
                try:
                    m.reads = m.base()
                except (DiagnosticError, NotImplementedError, TypeError, ValueError):
                    pass  # Python cannot read it: the engine does
        self._check_lane([m.reads[1] for m in self.marks], who)
        if self.fixed:
            return
        found = self._turns(compiler, reads, held)
        self.order = found[0].order if found else self._ordered(self._levels_shown(compiler, held))
        shifts = self._shifts(compiler, held) if self.within is not None else []
        compiler.core.enroll(*self._marks, *self._sums, self._line, *self._places, self._gone)
        self._wire(bool(shifts), found)
        for item, by in shifts:
            self._take_along(compiler, item, by)

    def _turns(self, compiler, reads, held) -> list:
        """The order the labels are first shown in and each that their marks come to after it, with when the
        labels go over to it (`turns`); none where the marks stand still, or where they go is not known here."""
        from .curve_labels import _joined, _on_screen

        if any(_reshaped(h, reads) for m in self.marks if m.reads is m.live and isinstance(m.mark, Mobject)
               for h in m.mark.get_family()) or any(
                _replaced(compiler, e.owner) for m in self.marks for v in m.reads if is_expr(v) for e in X.leaves(v)
                if e.op == X.Op.Read):
            return []
        spans = _joined([span for h in held for span in _on_screen(compiler, h)])
        try:
            return turns(self, compiler, reads, spans, self._ordered(None))
        except (DiagnosticError, NotImplementedError, TypeError, Unread, ValueError):
            return []

    def _levels_shown(self, compiler, held) -> list | tuple | None:
        """The marks' levels when the labels first show, where they are known."""
        levels = [m.reads[0] for m in self.marks]
        if not any(map(is_expr, levels)):
            return levels  # they never move
        if self.first is None:  # no play took a row: a still scene, or a timeline given as a tree
            present = vars(compiler).get("present")
            present = compiler._present_now() if present is None else present
            if any(id(m.node) in present for h in held for m, _ in h._column_places[1]):
                return self.levels_now()
        return self.first

    def _refuse_moves(self, compiler, held, who) -> None:
        for h in held:
            for m, stood in h._column_places[1]:
                now = _stands(m)
                if len(now) != len(stood) or not all(map(_same, now, stood)):
                    raise ValueError(f"{who}: {_named(h)} was moved after the column was made, or its size changed. The "
                                     "column places its labels: place the plot and its marks first and make the column "
                                     "last")
                for prop in PLACING:
                    for w in compiler.writers(m.node, prop):
                        if not _returns(w):  # (a fade ends where the column has the label)
                            raise ValueError(
                                f"{who}: {type(w).__name__} at {w.site[0]}:{w.site[1]} moves, turns or scales "
                                f"{_named(h)}. The labels follow their marks, at their own size: animate the marks and "
                                "leave the column out, and the labels go with them. (One plain shift of all the marks "
                                "and the whole column, in a play and not inside a group of animations, is the exception)")
            for n in _numbers(h):
                if n.value_tracker is not None and all(n is not known for known in h._column_places[2]):
                    raise ValueError(f"{who}: {_named(h)} holds a number that changes, and was a constant when the "
                                     "column was made. Make it follow a value from the start, "
                                     "P.DecimalNumber(tracker.value, value_range=(low, high)), and animate the tracker")

    # -- one shift of the plot and its labels ----------------------------------------------
    def _shifts(self, compiler, held) -> list:
        """The animations that shift all the marks and all of `held` as one, with the vector."""
        marks = [m.mark for m in self.marks]
        if not all(isinstance(m, Mobject) for m in marks):
            return []
        out = []
        for item in compiler.items:
            by, moved = _one_shift(compiler, item)
            if moved and all(_reaches(n, moved) for n in family_nodes([*marks, *held], "LabelColumn")):
                out.append((item, by))
        return out

    def _take_along(self, compiler, item, by) -> None:
        """The area goes with the plot, on the animation's own progress."""
        from palladion.timeline.animation import Change

        out, along = self.sign * by[self.out], by[self.axis]
        compiler.current = item
        compiler.change(Change(self._gone, "value", lambda p, cur: (cur[0] + item.alpha(p) * out,
                                                                    cur[1] + item.alpha(p) * along)),
                        compiler.intervals[id(item)])


def _one_shift(compiler, item) -> tuple:
    """`(vector, ids of the nodes)` of an animation that only shifts, all by one vector."""
    from palladion.mobject.animate import AnimationBuilder
    from palladion.timeline.composition import AnimationGroup

    if type(item) is not AnimationBuilder or item.lag_ratio or item._layout_calls or \
            isinstance(compiler.places[id(item)].parent, AnimationGroup):
        return None, ()
    moved = {id(v._real.node): v._ops for v in item._views.views.values() if v._ops}
    if any(op[0] != "shift" for ops in moved.values() for op in ops):
        return None, ()
    by = [[fold(sum(op[1][i] for op in ops)) for i in range(3)] for ops in moved.values()]
    return (by[0], moved) if by and all(all(map(_same, v, by[0])) for v in by) else (None, ())


def _reaches(node, moved) -> bool:
    while node is not None and id(node) not in moved:
        node = node.parent
    return node is not None


def _stands(m) -> list:
    """Where a member's node has it, and a path's own points, which an edit may move instead."""
    return [v for part in (*map(m.node.base, PLACING), vars(m).get("_pts", ()))
            for v in np.asarray(part, dtype=object).ravel()]


def _same(a, b) -> bool:
    return a is b or not is_expr(a) and not is_expr(b) and abs(a - b) < 1e-9



def _returns(item) -> bool:
    """Whether an animation leaves what it acts on where it was: a fade, a reveal, a call for
    attention."""
    from palladion.animation.creation import _Prepared
    from palladion.animation.fading import _Fade
    from palladion.animation.growing import GrowFromPoint
    from palladion.animation.indication import Indicate, Wiggle

    return isinstance(item, (_Fade, GrowFromPoint, _Prepared, Indicate, Wiggle))


def _reshaped(part, reads: Reads) -> bool:
    """Whether a value changes the shape of what Python reads as it starts: a region's outline,
    a number, a stroke drawn in part."""
    from palladion.plot.regions import MovingRegion

    if isinstance(part, DecimalNumber) and part.value_tracker is not None:
        return True
    drawn = [v for v in part._vertices.flat if is_expr(v)] if isinstance(part, MovingRegion) else []
    if part.node is not None:
        drawn += [e for name, es in part.node.authored_exprs() if name.startswith("trim_") for e in es]
    try:
        return bool(reads.followed(drawn))
    except Unread:  # the time, or where another object is drawn
        return True


def _replaced(compiler, read) -> bool:
    """Whether something a live box reads changes its shape on the timeline."""
    from palladion.timeline.presence import _subtree

    return read.channel.endswith("_box") and any(compiler.shapes.changing(n) for n in _subtree(read.node))


def _numbers(label) -> list:
    return [h for h in label.get_family() if isinstance(h, DecimalNumber)]


def _extent(label, dim: int) -> float:
    """A label's size along x (0) or y (1), its numbers at the largest their range allows."""
    from palladion.plot.regions import at_base

    try:
        with placing(label):
            size = float(at_base(label.length_over_dim(dim), "LabelColumn"))
    except (NotImplementedError, TypeError, ValueError):
        size = 0.
    if not math.isfinite(size) or size <= 0:
        raise ValueError(f"LabelColumn cannot measure {_named(label)}: give a label with ink, and a number whose "
                         "value is known at the start")
    more = [_growth(n, dim) for n in _numbers(label) if n.value_tracker is not None
            and not getattr(owner_of(n), "KEEPS_ROOM", False)]  # a `Readout` has the room in it
    # Beside each other their growths add; upward each grows about its own middle.
    return size + (max if dim else sum)(more or [0.])


def _reading(number, dim: int) -> tuple[int, float]:
    """Which way of a number's own runs along x (0) or y (1) of the scene, 0 where it reads and
    1 where it is high, and its sign there: a number may be turned by quarters."""
    above, M = scene_linear(number), frame_of(number).M
    row = np.asarray(M if above is None else matmul3(above, M))[dim, :2]
    if is_live(*row):  # turned by a value
        return dim, 1.
    row = row.astype(float)
    own = int(np.argmax(np.abs(row)))
    return own, 1. if row[own] >= 0 else -1.


def _growth(number, dim: int) -> float:
    """How much larger a number that follows a value can become."""
    return sum(_growths(number, dim))


def _growths(number, dim: int) -> tuple[float, float]:
    """How far a number that follows a value can come to reach past what it shows, below and above it
    along x (0) or y (1), by its own arrangement (`tex.arrangement`) with each digit as large as the
    largest. A number between the ends of its range has no more digits than one of them, and no other
    signs. It grows away from the edge it keeps."""
    from palladion.plot.regions import at_base
    from palladion.tex.arrangement import lay_out
    from palladion.tex.digits import NUMBERS
    from palladion.tex.following import CHOICE

    number._declare()
    with placing(number):
        at, held = number._value_now(), number._stands_at()
        wide = float(at_base(number.length_over_dim(dim), "LabelColumn"))
    follow, (own, sign) = number._follow, _reading(number, dim)
    if follow.even:
        low, high = at_base(follow.layout.box, "LabelColumn", held)[2 * own:2 * own + 2]
        room, _ = number._slots_room(at)
        before, after = (float(v) * wide / (high - low) for v in (low - room[own], room[own + 2] - high))
        return (before, after) if sign > 0 else (after, before)
    typeset = follow.fmt, follow.composition, number._structure
    boxes, fmt = CHOICE.boxes(*typeset, number.node.style.font_size), CHOICE.layout_format(*typeset)
    buff, gap = number._buffs()

    def size(value, boxes) -> float:
        box = lay_out(NUMBERS, value, fmt, boxes, buff=buff, unit_gap=gap).box
        return box[2 * own + 1] - box[2 * own]

    widths, heights = zip(*(boxes[str(d)] for d in range(10)))
    largest = {**boxes, **dict.fromkeys(map(str, range(10)), (max(widths), max(heights)))}
    now, most = size(at, boxes), max(size(v, largest) for v in (at, *number.value_range))
    if own and min(at, *number.value_range) < 0:  # a minus hangs lower after a short digit
        most += (max(heights) - min(heights)) / 2
    more, edge = (most / now - 1.) * wide, number.edge_to_fix[own] * sign
    before = 0. if edge < 0 else 1. if edge > 0 else .5
    return before * more, (1. - before) * more


def _where(area) -> str:
    return f"the area {area.name!r}" if area.name else "the area"


def _named(label) -> str:
    if isinstance(label, DecimalNumber) and label.value_tracker is not None:  # its TeX is every digit it can show
        return "the label " + (f"{label.key!r}" if label.key else "that is a number")
    words = getattr(label, "text", None) or getattr(label, "tex_string", None)
    return f"the label {words!r}" if isinstance(words, str) else f"the label {label!r}"


def _color(label):
    inked = label.family_members_with_points()
    return (inked[0] if inked else label).get_color()


def _columns(compiler) -> list:
    """Each column the scene reaches, with those of its labels and leaders, and of its
    copies', that it reaches."""
    found: dict = {}
    for h in compiler._declaring_handles():
        if (places := vars(h).get("_column_places")) is not None:
            found.setdefault(id(places[0]), (places[0], []))[1].append(h)
    return list(found.values())


def _follow_shifts(compiler) -> None:
    """Before any clip is written: while the plot and its labels are shifted as one, the
    labels go on following the marks and take no clip of their own, which would hold them to
    the places they had."""
    if vars(compiler).get("_column_shifts_declared"):
        return
    compiler._column_shifts_declared = True
    for plan, held in _columns(compiler):
        for item, _ in plan._shifts(compiler, held):
            for n in family_nodes(held, "LabelColumn"):
                compiler.live(n, "translation", item)


def _settle(compiler) -> None:
    """Every reached label and leader asks for this; each column is settled once."""
    if vars(compiler).get("_columns_settled"):
        return
    compiler._columns_settled = True
    for plan, held in _columns(compiler):
        plan.settle(compiler, held)


__all__ = ["LabelColumn"]
