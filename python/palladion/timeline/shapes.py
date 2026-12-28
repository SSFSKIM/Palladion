"""Changes of shape in one compile: an object draws another outline inside itself (C3, step 5 of the core).

`Transform(a, b)` gives each node that draws `a` one more drawing, an outline the build captures from the two and
pairs (`core.nodes.Captured`), and steps the node's `choice` to it where the change begins. `ReplacementTransform(a, b)`
does the same to `b`, which stands in `a`'s place from then on, and steps back to `b`'s own drawing at the end. So
the object's place, turn, size, paint, opacity, order and visibility stay its own, and take other clips meanwhile.

**What is written** (`Shapes.write`), once every animation has written its clips:

- the action's one clock, a tracker, of which each pair's progress is an expression;
- the way there: the middle of the target less the middle of the source, `D`, by which the object's own place moves
  (c1 D for a `Transform`, -c0 D for a replacement, c0 + c1 = 1 the shares of the two outlines), and which the
  outlines leave out (`OutlineEnd.move`). So the object turns about its own middle on its way. Under a lag each pair
  has a progress of its own, and the way stays in the outlines;
- the paint, as changes of what differs between the ends. Another animation that changes the same paint of the
  object meanwhile keeps it from where it begins, and so does a later change of shape;
- `choice`, in one walk over all of a node's drawings (`_choices`).

**What has no partner** is drawn by a child of the leaf it repeats, which moves, turns and fades with it. After a
`Transform` it stays there, and a change of the leaf's paint, reveal or outline is written on it too (`_shared`).
A later change of shape finds it among the object's parts (`tree`), and nobody else does: `len(a)` and `a[i]` are what
the author made. A leaf of `a` that has become nothing draws nothing, and no later change of shape counts it.

**A change that begins inside another** of the same object takes the outline of that moment as its source, and the
first one's way and paint stop there.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace
from functools import cached_property, reduce
from itertools import islice, takewhile

from palladion import expr as X
from palladion.core import Group, PathSwitch, Tracker
from palladion.core import nodes as N
from palladion.core.properties import LINEAR, PLACING
from palladion.core.scene import SceneInvalid
from palladion.core import timing as T
from palladion.expr import Expr, reads_in
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import effects, in_frame
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.mobject.membership import CARRIER, SEAT, _is_root, members_now, placed_by_layout, register_owner, steady
from palladion.morph import family
from palladion.paint import node as gradients

from . import mapped
from .animation import Change
from .lens import changed_by, takes_off
from .goes_on import of_itself
from .holding import in_space
from .in_time import InTime
from .makeup import Made, Makeup, Outline
from .named_order import is_flat
from .presence import _above

PAINT = {"fill_color": 3, "fill_opacity": 1, "stroke_color": 3, "stroke_opacity": 1, "stroke_width": 1}
_SEEN = ("fill_opacity", "stroke_opacity")
# What a leaf writes on its own outline, which a part of it with no partner has too; its place, opacity and
# visibility it takes from the leaf that holds it.
_SHARED = frozenset((*PAINT, "brightness", "trim_start", "trim_end", "dash_offset", "geometry"))
_GOES_WITH = frozenset((*PLACING, "opacity"))  # and what is drawn beside a leaf has from the leaf that holds it
_PAINTS = (N.LinearGradient, N.RadialGradient, N.StopList, N.GradientStop)  # what a leaf's gradient is made of, under it
_LOOK = ("fill_rule", "join", "cap", "miter_limit")  # how a node draws an outline (`core.nodes.Captured.look`)
NOWHERE = 1e-9  # a way shorter than this is none
REACH = 1024.0  # a way's middles are taken within this far of the scene's (a graph with a pole reaches past all numbers a frame holds)
_FAR = 1e9  # the edge of a box that has nothing in it


class ShapeOrder(DiagnosticError, NotImplementedError):
    """Two changes of one object's shape that begin at once, or in no order the timeline tells (MANIM_FORM_UNSUPPORTED)."""


class _Drawn(Mobject):
    """What a change of shape draws beside an object's own leaves, as a part of it for what comes after; `into`, what that was
    drawn into."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True

    def __init__(self, node, into=None):
        super().__init__(node)
        self._into = into

    def _made_filled(self) -> bool:
        from palladion.mobject.animate import fills

        return super()._made_filled() if self._into is None else fills(self._into)


class _Drawings(Owner):
    """What holds drawings of the object `carries` beside its leaves: all of one that draws nothing itself, or what a change of
    shape drew more out of a leaf of it that something acts on alone later (`Shapes._aside`). They lie directly over the node `by`,
    or `under` it; None: over all there is. `paints`: whether they are painted by themselves, and not with that leaf (`Shapes._shared`)."""

    def __init__(self, shape, carries, by, under: bool, paints: bool):
        Mobject.__init__(self, Group(type_name="Drawings"))
        register_owner(self)
        self.node.site = shape.item.site
        self.carries, self.by, self.under, self.paints, self._PAINTED_ELSEWHERE = carries, by, under, paints, not paints
        self._lies_beside = next((m.node for m in reversed(shape.carriers) if m.by is by), by), under  # (`presence`)
        in_frame.joined(carries, [self])


@dataclass(eq=False)
class Pair:
    """Two aligned ends (`morph.family.End`) and the node that draws the outline between them by `choice`. `own`: the
    leaf of the object that stays on screen; else a child of the one of `leaves`, or `aside`, in what holds that, or drawn out of
    `leaves` together (an arrival)."""

    source: object
    target: object
    node: N.Node
    choice: int
    captured: N.Captured
    index: int
    own: bool
    leaves: tuple = ()
    shape: Shape = None
    aside: bool = False
    beside: N.Node | None = None  # of one that comes or goes by its opacity: the nearest that does neither
    turn = False  # whether it is a `Turn` of a change that goes as one

    @property
    def inside(self) -> bool:
        """Whether it is drawn in the node of a leaf, and shines as that does."""
        return len(self.leaves) == 1 and not self.aside

    @property
    def passing(self) -> bool:
        """Whether it comes or goes by its opacity: a part that the other one lacks."""
        return self.source.faded != self.target.faded


@dataclass(eq=False)
class Shape:
    """One change of shape: `item` as the timeline plays it, `by` what makes its pairs (itself, or what it holds)."""

    item: object
    by: object
    clock: object
    stays: bool  # a Transform: the object keeps the outline; else it comes back to its own at the end
    drawer: str  # whose nodes draw it: "source" or "target"
    progress: Tracker
    pairs: list = field(default_factory=list)
    nodes: tuple = ()  # the object's outermost nodes, which its way moves
    hidden: list = field(default_factory=list)  # the leaves whose own ink is not to be seen beside what a child draws
    carriers: list = field(default_factory=list)  # the `_Drawings` that hold pairs of it
    casts: list = field(default_factory=list)  # (a picture it casts, the one like it at the other end, a pair's index, whether it came with this)
    shapes: object = None
    apart: tuple | None = None  # how far its way goes, where the object's own place goes it; `jumps`: from its first frame
    jumps: bool = False
    posed: bool = False  # `staggered`, and something else turns or sizes it meanwhile: its way is none of the outlines' (`Shapes._way`)
    went: Tracker | None = None  # how far its way goes, for what asks before it is written (`Shapes.went`)
    way: tuple | None = None  # how far its way goes in the scene, for what is written after it
    one = False  # whether the two go as one shape (`as_one.One`), which has no pairs

    def at(self, p, index: int):
        """The progress of pair `index` at the animation's own progress `p`."""
        return settled(self.by._progress(p, index, len(self.pairs), self.pairs[index].source.when))

    def shares(self, p, index: int) -> tuple:
        return shares(self.at(p, index), self.by._path_arc())

    @property
    def moving(self):
        """The animation's own progress, wherever it is read."""
        return self.progress.read("value", 0)

    def last(self, index: int) -> float:
        return float(self.at(1.0, index))

    @property
    def staggered(self) -> bool:
        """Whether each part has a progress of its own, so that the object goes there by no one way."""
        return bool(self.by.lag_ratio) and len(self.pairs) > 1 or any(p.source.when is not None for p in self.pairs)

    def goes(self, node) -> set:
        """Along which axes its way moves `node`, before any clip is written: both where that is not known then."""
        if node not in self.nodes or self.staggered and not any(
                w is not self.item for prop in LINEAR for w in self.shapes.compiler.writers(node, prop)):
            return set()
        apart, _ = self.shapes._apart(self, lay=False)
        return {k for k, x in enumerate(apart or ()) if isinstance(x, Expr) or abs(x) > NOWHERE}


@dataclass(eq=False)
class _Course:
    """What a change of shape by itself makes of a property: `value(its progress, what it finds)`, and `end`, the numbers it goes
    to where they are known. `beside`: the accents that play meanwhile, which have no part in what it finds (`Shapes._stood`). Of
    an opacity, `times(its progress)`: how much there
    is of a part that comes or goes, None where all of it is there throughout."""

    shape: Shape
    value: object
    beside: tuple = ()
    times: object = None
    end: tuple | None = None
    own: tuple | None = None
    known: bool = False


def settled(r):
    """A progress, at 0 or 1 where a rate function's rounding leaves it a few units beside."""
    tol = 4 * math.ulp(1.0)
    if isinstance(r, Expr):
        return X.where(abs(r - 1.0) <= tol, 1.0, X.where(abs(r) <= tol, 0.0, r))
    return 1.0 if abs(r - 1.0) <= tol else 0.0 if abs(r) <= tol else r


def shares(r, arc: float) -> tuple:
    """`(re c0, im c0, re c1, im c1)` at progress `r`: a point goes along c0 p0 + c1 p1, c0 + c1 = 1, straight or along
    Manim's `path_along_arc(arc)`."""
    if not arc:
        return 1.0 - r, 0.0, r, 0.0
    h = arc / 2
    if isinstance(r, Expr):
        s, a = X.where(X.eq(r, 1.0), 1.0, X.sin(r * h) / math.sin(h)), (r - 1.0) * h
        u, v = s * X.cos(a), s * X.sin(a)
    else:
        s, a = 1.0 if r == 1.0 else math.sin(r * h) / math.sin(h), (r - 1.0) * h
        u, v = s * math.cos(a), s * math.sin(a)
    return 1.0 - u, -v, u, v


def leaf_of(end):
    """The node an end takes its outline and paint from; None for a point of a collection that draws nothing."""
    h = end.handle
    return None if h is None or not (h._has_own_points() or h.submobjects) else h.node


def _ending(c: Change, end: tuple) -> Change:
    """`c`, a change from the current value straight to another, with the end `end`: as far on its way at each instant."""
    def toward(value):
        def there(p, cur):
            none, one = (tuple(map(X.lift, value(p, (x,) * len(end)))) for x in (0., 1.))
            return tuple(x + (e - x) * (1. + a - b) for x, e, a, b in zip(cur, end, none, one, strict=True))

        return there

    if c.tween is not None:
        start, _, rate = c.tween
        return replace(c, value=lambda p, cur: tuple(x + (e - x) * rate(p) for x, e in zip(cur, end, strict=True)), destination=end,
                       tween=(start, end if len(end) > 1 else end[0], rate))
    finish = c.finish and toward(lambda p, cur: c.finish(cur))
    return replace(c, value=toward(c.value), destination=end, finish=finish and (lambda cur: finish(1., cur)))


def _reading(c: Change, its) -> Change:
    """`c` with `its(property, component, captured)` for each property of its node that it reads."""
    def leaf(e):
        r = e.owner if e.op == X.Op.Read else None
        if r is not None and r.node is c.node and r.channel == "property":
            return X.lift(its(c.node.property_names()[r.property], r.component, r.captured))

    def by(fn):
        return fn and (lambda *a: X.replace_leaves(tuple(map(X.lift, fn(*a))), leaf))

    return replace(c, value=by(c.value), finish=by(c.finish), tween=None, destination=None)


class Shapes:
    def __init__(self, compiler):
        self.compiler = compiler
        self.all: list[Shape] = []
        self._of: dict[int, list[Pair]] = {}  # node id -> the pairs it draws, in time
        self._movers: dict[int, list[Shape]] = {}  # node id -> the changes whose way moves it
        self.makeup = Makeup()  # what each object is made of, in time
        self._carriers: dict[int, list[tuple]] = {}  # handle id -> `(the Transform, its _Drawings)` that draw it, or more of it
        self._acting: dict[int, list] = {}  # item id -> the sets of the ids of what it acts on (`_acts`)
        self._parts: dict[int, list[Pair]] = {}  # leaf id -> what a Transform draws beside it
        self._written: list[tuple] = []  # (the item, a way to write it again, its node, its property)
        self._writing = False  # whether what is written now are the changes of shape themselves
        self._has_paint = True  # whether what `on_another` writes on has a paint of its own by then
        self._next: dict[int, int] = {}  # handle id -> how many of its `_pending`, from the first on, are planned
        self._gone: dict[int, tuple] = {}  # id of a leaf that becomes nothing -> (its choice then, in time (the change, the leaf it stands by from there))
        self._staying: dict[int, dict] = {}  # id(shape) -> `id of an end -> the pair that stays there` (`_gone_with`)
        self._moved: list[tuple] = []  # (the item, the node, the property) of what moves or fades something after a change
        self._reached: dict[tuple, frozenset] = {}
        self._ends_of: dict[int, dict] = {}  # item id -> what it gives each outline by all of them (`as_the_whole`)
        self._firsts: dict[int, int | None] = {}  # item id -> the frame it begins on, once the solve is read
        self._sources: dict[int, list] = {}  # node id -> the replacements that take what it draws away
        self._copies: dict[int, tuple] = {}  # id(copy of a node that an instant reads) -> (the node, `id(node) -> copy` there)
        self.ways: dict[int, Tracker] = {}  # what holds the way of those whose length the build finds, by its id
        self.round: set[int] = set()  # the intervals of those whose ends go by what they change (`_comes_round`)
        self._begins: set[int] = set()  # the instants at which a child takes the paint it begins with
        self._courses: dict[tuple, list[_Course]] = {}  # (node id, property) -> what changes of shape make of it, in time
        self._plays: dict[int, tuple] = {}  # id of an accent's clip -> (it, `alone(its progress, what it plays on)`)
        self._edits: dict[int, tuple] = {}  # the same of an animation that leaves an opacity, on a part that comes or goes
        self._kept: dict[tuple, tuple] = {}  # (id(shape), id(a read of its start)) -> (the read, what holds it)
        self._order: dict[tuple, bool] = {}
        self._aims: list[tuple] = []  # (the clip, who plays it, its interval) of what may go to where a target will stand
        self.stated = False  # whether every way is written
        self._ways: dict[tuple, tuple] = {}
        self._gave: list[tuple] = []  # (a handle, what it had to say of what it casts), for `close`
        self._lent: dict[int, object] = {}  # id of a picture an object casts only while a replacement runs -> that

    @cached_property
    def _pending(self) -> dict[int, list]:
        """`id(handle) -> the Transforms of it`, until they are planned."""
        out, lens = {}, self.compiler.lens
        for item in self.compiler.items:
            if (whole := item._reshapes) is not None:
                for h in lens.family(item, whole):
                    out.setdefault(id(h), []).append(item)
        return out

    @cached_property
    def _in_time(self) -> InTime:
        return InTime(lambda a, b: self.compiler._before(_item_of(a), _item_of(b)))

    @property
    def carries(self) -> bool:
        """Whether a `Transform` drew something of an object beside its leaves."""
        return bool(self._carriers)

    # -- order ---------------------------------------------------------------------------------
    def began(self, play, item) -> bool:
        """Whether `play` began before `item` does."""
        return self.compiler.lens.begun(play, item) is True

    def over(self, play, item) -> bool:
        return self.compiler.lens.over(play, item)

    def _begun(self, its: list, item):
        """Those of `its` that began before `item`, the last one first."""
        n = self._in_time.count(its, lambda x: self.began(_item_of(x), item))
        return (x for x in reversed(its) if self.began(_item_of(x), item)) if n is None else (its[k] for k in range(n - 1, -1, -1))

    def _interval(self, item):
        return self.compiler.lens.interval(item)

    # -- what an object is made of ----------------------------------------------------------------
    def _version(self, item, h) -> Made | None:
        if waiting := self._pending.get(id(h)):
            planned = self.compiler.__dict__.get("_planned", ())
            for play in islice(waiting, self._next.get(id(h), 0), None):
                if id(play) in planned:
                    continue
                if self.began(play, item):
                    self.compiler.plan(play)
                elif self._in_time.holds(waiting):
                    break  # nor has what comes after it
            k = self._next.get(id(h), 0)
            while k < len(waiting) and id(waiting[k]) in planned:
                k += 1
            self._next[id(h)] = k
        return next((v for v in self._begun(self.makeup.of.get(id(h), ()), item) if v.by.stays or not self.over(v.by.item, item)), None)

    def _members(self, item, h, itself: bool = False, lazy: bool = False, gone: bool = False) -> tuple:
        """`(what h is made of as item finds it, its members then)`, with those of its own that have become nothing if `gone`; a line of
        the script may have changed the members since the last change of shape, which knows a stand-in with those of its time
        (`timeline.regroup`). `lazy`: a text that has not declared its letters has none."""
        if not lazy:
            h.submobjects  # declares them
        now, edits = self.compiler.lens.slots(item, h, itself)
        for then in (h, *reversed(vars(h).get("_stood", ()))):
            if (v := self._version(item, then)) is not None:
                same = then is h and edits == v.edits
                return v, self.makeup.parts(v, None if same else now, over=self.over(v.by.item, item), gone=gone)
        return None, now

    def tree(self, item, handle, what: str, site=None, lazy: bool = False, gone: bool = False):
        """The family of `handle` as `item` finds it (`morph.family._Mob`): what a replacement put in its members'
        places, what an earlier change of shape added, and without what that left as nothing; or, if `gone`, with a part of
        its own that it left so as the faded copy that it is, which `item` may take up again."""
        from palladion.morph.family import _Mob, duplicate

        seen, itself = {}, self.compiler.lens.itself(item, handle)

        def walk(h, path: str):
            v, members = self._members(item, h, itself, lazy, gone)
            if gone and v is not None and v.nothing is not None and self.over(v.by.item, item):
                return self._faded(item, h, v)
            points = bool(h._has_own_points()) if v is None else v.itself[self.over(v.by.item, item)]
            if points:
                if id(h) in seen:
                    raise duplicate(handle, h, seen[id(h)], path, what, site)
                seen[id(h)] = path
            return _Mob(h, points, [walk(m, f"{path}[{i}]") for i, m in enumerate(members)],
                        shows=vars(h).get("_shows") if v is None else v.shows)

        return walk(self.compiler.lens.name(item, handle), "")

    def _faded(self, item, h, v: Made):
        """`h`, which has become nothing by `v`, as `item` finds it: a faded copy of what it went the way of, or a point of that."""
        from palladion.morph.family import _Mob

        pair, of = v.nothing, h
        point = (pair.target if pair.shape.last(pair.index) == 1.0 else pair.source).point
        while v is not None and v.nothing is not None and self.over(v.by.item, item):
            if (by := self._gone_with(v.nothing)) is v.nothing:  # all of the object did
                break
            of = by.source.by or by.source.handle if by.own else _Drawn(by.node)
            v = self._version(item, of)
        shows = vars(of).get("_shows") if v is None else v.shows
        return _Mob(h, True, shows=shows) if of is h else _Mob(h, True, faded=not point, point=point, of=of, shows=shows)

    def settle(self, item, handle) -> None:
        """Plans each `Transform` of what `handle` holds that began before `item`: what it makes of it is known then."""
        if self._pending:
            for h in handle.get_family():
                self._version(item, h)

    def drawn_for(self, item, h) -> tuple:
        """What draws of `h` as `item` begins what no leaf of it does."""
        return tuple(m for x in (h, *vars(h).get("_stood", ())) for s, m in self._carriers.get(id(x), ())
                     if not self.began(item, s.item) and item is not s.item)

    def last_of(self, handle, item) -> Shape | None:
        """The last change of `handle`'s shape that began before `item`."""
        self._version(item, handle)
        return next((v.by for v in self._begun(self.makeup.of.get(id(handle), ()), item) if v.by.stays), None)

    def _give(self, shape: Shape, tree) -> None:
        """What the object is made of from here on, read off its aligned tree (`Makeup.give`): each copy that the alignment made has a
        handle of its own, on the node that draws it."""
        from palladion.mobject.collection import VGroup, projection

        pairs = dict(zip((id(m) for m in family.walked(tree) if m.points), shape.pairs, strict=True))

        def draws(m) -> Outline:
            pair = pairs[id(m)]
            end = pair.target if not shape.stays or shape.last(pair.index) >= .5 else pair.source
            itself = pair.own or m.handle is not None and pair.node is m.handle.node
            there = not self._ends_as_nothing(pair) if shape.stays else pair.own  # else the object draws itself again
            return Outline(itself, there, end.handle if end.shows is None else end.shows, pair)

        def stands(m, its: list):
            if m.points:
                out = _Drawn(pairs[id(m)].node)
                out._shows = draws(m).shows
            else:
                out = projection(VGroup() if m.handle is None else m.handle, its)
            out._submobjects = its
            return out

        self.makeup.give(tree, shape, draws, stands, keeps=shape.stays, edits=lambda h: self.compiler.lens.changes(shape.item, h))

    # -- planning ------------------------------------------------------------------------------
    def beside(self, play) -> bool:
        """Whether something of what `play` puts in another's place is in sight as it begins, or comes at once with it by
        a replacement written before. As in Manim it stays where it is then, and the other one goes there and leaves:
        that one draws the change."""
        return self.compiler.lens.late(play) and bool(play.replaces())

    def plan(self, item, by, ends: list, *, stays: bool, drawer: str, handle, tree=None) -> Shape:
        """The change of shape of `handle` that `item` plays, its aligned `ends` drawn by `handle`'s nodes: it begins as
        the sources and goes to the targets. `tree`: `handle`'s aligned family, for what comes after a `Transform`."""
        c = self.compiler
        clock = c.clock(item)
        c.item_of.setdefault(id(clock.interval), c.lens.played(item))  # a lagged group's beat
        progress = Tracker(type_name="Progress")
        progress.site, progress.value = item.site, (0.0, 0.0)
        item._moved = {}  # `animation.moved` of what it writes
        shape = Shape(item, by, clock, stays, drawer, progress)
        used: dict[int, N.Node] = {}
        after: dict[int, N.Node] = {}  # id of a node -> its child that draws the last pair so far, or holds what does
        last = at = None  # the leaf the copies that follow repeat, or go with, and its place among the ends
        wholes = self._wholes(item, tree) if stays and tree is not None and len(ends) > 1 else None
        nodes = [None if (e := pair[drawer == "target"]).handle is None else (e.by or e.handle).node for pair in ends]
        for i, (source, target) in enumerate(ends):
            mine, other = (source, target) if drawer == "source" else (target, source)
            leaf = nodes[i]
            arrives = mine.faded and mine.handle is other.handle
            first = leaf is not None and (not mine.faded or mine.by is not None) and id(leaf) not in used
            own, aside = first and isinstance(leaf, N.DRAWS) and self.own(leaf) is not None, None
            for n in (leaf, leaf_of(other)):
                if isinstance(n, N.DRAWS):
                    self._refuse_in_one(item, n)
            if own:
                node, leaves = leaf, ()
                c._enroll(leaf)
            else:
                under = leaf if leaf is not None and id(leaf) not in used and not arrives and not mine.again else last
                leaves = tuple(used.values()) if arrives else () if under is None else (under,)
                if arrives and handle.node is not None:
                    under = handle.node
                elif under is last and wholes and wholes[i]:
                    k = at if last is not None else next((k for k in range(i + 1, len(ends)) if nodes[k] is not None), None)
                    aside, bare = (None, True) if k is None else self._aside(item, wholes[i], nodes[k], wholes[k][0], last is None)
                    leaves = () if bare else leaves
                    if aside is not None or bare:
                        under = self._drawings_of(shape, wholes[i][0], aside, last is None, bare, after)
                if under is None:
                    under = self._drawings_of(shape, handle, None, False, True, after)
                if any(n.group_part == fb.Part.Clip for n in _above(under)):
                    raise NotImplementedError(
                        f"{type(by).__name__} at {item.site[0]}:{item.site[1]}: {handle!r} is the one shape that a layer shows inside "
                        "(`clip=`), and this makes several of it: join them into one, `P.Union(...)`, or give the layer them as `mask=`")
                node = PathSwitch([], type_name="Unpaired")
                node.site, node._of_a_play = item.site, True
                self._put_in(under, node, after)
                if (holder := next((m for m in shape.carriers if m.node is under), None)) is not None and holder.paints:
                    holder._submobjects.append(_Drawn(node, next((e.handle for e in (target, source) if e.handle is not None), None)))
                if first and isinstance(leaf, N.DRAWS):
                    shape.hidden.append(leaf)  # its own drawing goes by a value: a child draws instead
            n = node
            while n.parent is not None and after.get(id(n.parent)) is not n:
                after[id(n.parent)], n = n, n.parent
            if first:
                last, at = leaf, i
                used[id(leaf)] = leaf
            pair = Pair(source, target, node, 0, None, i, own, leaves, shape, not own and under is not None and under not in leaves)
            shape.pairs.append(pair)
            for n in leaves if stays else ():
                self._parts.setdefault(id(n), []).append(pair)
        arc = by._path_arc()
        for pair in shape.pairs:
            pair.captured = N.Captured(
                self._end(pair.source, False), self._end(pair.target, drawer == "target" and pair.own), clock.interval,
                shape.shares(shape.moving, pair.index), turned=bool(arc), site=item.site)
            pair.choice = N.draw(pair.node, pair.captured)
            self._place(pair)
        self._at_once(shape)
        self._room(shape)
        if by._moves:
            shape.nodes = tuple(m.node for m in c.lens.at(item, handle).tree._carriers())
            shape.nodes += tuple(m.node for m in shape.carriers if not any(
                n is x for n in _above(m.node) for x in shape.nodes)) if shape.nodes else ()
            for n in shape.nodes:
                self._movers.setdefault(id(n), []).append(shape)
        self._casting(shape)
        shape.shapes = self
        self.all.append(shape)
        if tree is not None:
            self._give(shape, tree)
            if stays and any(p.passing for p in shape.pairs):
                self._beside(shape, tree)
        return shape

    def even(self) -> None:
        """Once every change of shape is planned, and before an animation writes on a gradient: what draws one has as many
        colours as its ends, of which another change may have given one more; and a leaf as many as the parts with no partner
        that it holds, on which is written what is written on it."""
        def colours(n, part) -> int:
            return len(g.stops) if n is not None and isinstance(g := gradients.read(n, part), gradients.Gradient) else 0

        pairs = [p for s in self.all if s.by._repaints for p in s.pairs] + [p for s in self.all if not s.by._repaints for p in s.pairs if not p.own]
        more = [p for p in pairs if gradients.takes_gradients(p.node)]
        for pair in more:
            if len(pair.leaves) == 1 and not pair.own and gradients.takes_gradients(pair.leaves[0]):
                gradients.alike(pair.node, pair.leaves[0])
        while more:
            grown = set()
            for pair in more:
                for part in gradients.PARTS:
                    if not (have := colours(pair.node, part)):
                        continue
                    ends = [leaf_of(e) for e in (pair.source, pair.target)]
                    held = pair.leaves if len(pair.leaves) == 1 and not pair.own and colours(pair.leaves[0], part) else ()
                    most = max(have, *(colours(n, part) for n in (*ends, *held)))
                    for n in (pair.node, *held):
                        if colours(n, part) < most:
                            gradients.grow(n, part, most)
                            grown.add(id(n))
            more = more if grown else []

    def _refuse_in_one(self, item, leaf) -> None:
        """Refuses a change part by part of what goes over as one shape then, or of a part that did."""
        last = next((p for p in reversed(self._of.get(id(leaf), ())) if self.began(p.shape.item, item)), None)
        if last is None or not last.turn or not (last.shape.stays or not self.over(last.shape.item, item)):
            return
        if not self.over(last.shape.item, item) or not last.shape.lands:
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(item)} begins while {_said(last.shape.item)} takes the object over as one shape, which has no parts on its "
                "way. Give this one as_one=True too: it goes on from the shape there is then. Or start it when the first is over",
                *item.site[:2])
        if last.own:
            raise last.shape.refuse_part(item)

    def _room(self, shape: Shape) -> None:
        """Lays gradients that can also be what paints the ends, before any animation writes on one."""
        who = f"{type(shape.by).__name__} at {shape.item.site[0]}:{shape.item.site[1]}"
        for pair in shape.pairs:
            leaves = [leaf_of(e) for e in (pair.source, pair.target)]
            blends = {n.blend for n in leaves if n is not None}
            if len(blends) > 1:
                raise NotImplementedError(f"{who}: its shapes have different blend modes, and one shape that turns into "
                                          "another has one all through: give both the same, or fade from one to the other")
            if not pair.own and blends:
                pair.node.blend = blends.pop()
            if any(n is not None and vars(n).get("lit") is not None for n in (pair.node, *leaves)):
                raise SceneInvalid("a shape with light on it does not turn into another yet, for its form would have to: fade "
                                   "from one to the other, `P.FadeOut(a)` and `P.FadeIn(b)`, or take the light off, "
                                   "`a.set_light(None)`", shape.item.site)
            if pair.own and not shape.by._repaints:
                continue
            for n in (pair.node, *(pair.leaves if len(pair.leaves) == 1 else ())):
                for part in gradients.PARTS if gradients.takes_gradients(n) else ():
                    gradients.room(n, part, leaves, who, shape.item._made_seq)

    # -- what the object casts (`mobject.effects`) ---------------------------------------------------
    def _casting(self, shape: Shape) -> None:
        """The shadow, the glow and the blur of the object go to the other one's too, or come from them. Where that one alone
        has one, the object has one like it, unseen but for what this change makes of it. What has no partner is drawn
        inside a leaf, and is in the picture of that."""
        at = 0 if shape.drawer == "source" else 1
        drawn = [(p.index, (p.source.by or p.source.handle, p.target.handle)) for p in shape.pairs if p.own]
        whole = shape.by.mobject, shape.by.target_mobject
        if whole[at].node is not None and all(hs[at] is not whole[at] for _, hs in drawn):
            drawn.append((0, whole))
        for i, ends in drawn:
            h, other = ends[at], ends[1 - at]
            theirs = [c for c in effects.cast_by(other) if (play := self._lent.get(id(c.draws[0]))) is None or not self.over(
                play, shape.item)]
            pairs = effects.matched(effects.cast_by(h), theirs)
            out = [(effects.unseen(h, like) if mine is None else mine if like is None else effects.enough(
                mine, len(like.draws)), like, i, mine is None) for mine, like in pairs]
            if not shape.stays:
                self._lent.update((id(x.draws[0]), shape.item) for x, _, _, new in out if new)
            if any(x is not mine for (x, *_), (mine, _) in zip(out, pairs)):
                self._give_casts(h, [x for x, *_ in out])
            shape.casts += out

    def _give_casts(self, h, casts: list) -> None:
        """`h` casts `casts` for this compile, each drawn beside its node."""
        names = ("_casts", "_laid_under", "_laid_over", "_cast_nodes")
        self._gave.append((h, {k: h.__dict__[k] for k in names if k in h.__dict__}))
        effects.give(h, casts)
        effects.tie(h, apart=False)
        if (up := h.node.parent) is not None:
            self.compiler._enroll(up)
            k = next(i for i, n in enumerate(up.children) if n is h.node)
            for name, step in (("_laid_under", 0), ("_laid_over", 1)):
                for n in [n for n in h.__dict__[name] if n.parent is None]:
                    n.parent = up
                    up.children.insert(k + step, n)
                    k += 1

    def close(self) -> None:
        """The compile is over: what it gave the author's objects goes with it."""
        for h, had in reversed(self._gave):
            for k in ("_casts", "_laid_under", "_laid_over", "_cast_nodes"):
                h.__dict__.pop(k, None)
            h.__dict__.update(had)
        self._gave.clear()

    def in_place(self) -> list:
        """`(a node, the one it takes the place of)`, for a shadow thrown on a wall, which is of what stands there."""
        out = []
        for s in self.all:
            if s.drawer == "source" or s.by._keeps_source():
                continue
            ends = [(p.node, leaf_of(p.source)) for p in s.pairs] + [(s.by.target_mobject.node, s.by.mobject.node)]
            out += [(n, source) for n, source in ends if n is not None and source is not None and n is not source]
        return out

    def _cast(self, shape: Shape) -> None:
        """The numbers of what the object casts, from one end's to the other's."""
        c, item, first = self.compiler, shape.item, shape.drawer == "source"
        for cast, like, index, new in shape.casts:
            for of, nodes, prop, none in effects.parts(cast):
                far = number = None  # the other end's; None: as this one's, unseen
                if like is not None:
                    n = of(like)
                    number = self._held(n, prop, item)
                    far = number or tuple(n.read(prop, k, captured=True) for k in range(getattr(type(n), prop).components))
                if new:  # as the other one has it, unseen
                    hidden = [None if v is None else tuple(0.0 if k == none else x for k, x in enumerate(v)) for v in (number, far)]
                    for n in nodes:
                        self._begin(shape, n, prop, *hidden)
                live = prop in c.followed(nodes[0], item)
                if live and first or like is None and none is None:
                    continue  # it goes by its value, or stays
                base = nodes[0].base(prop)
                own = (base if isinstance(base, tuple) else (base,)) if live else None
                if far is not None and not live and number == self._held(nodes[0], prop, item):
                    continue

                def value(p, cur, far=far, own=own, none=none, index=index):
                    r, here = shape.at(p, index), cur if own is None else own
                    there = far if far is not None else tuple(0.0 if k == none else v for k, v in enumerate(here))
                    a, b = (here, there) if first else (there, here)
                    return tuple((1.0 - r) * x + r * y for x, y in zip(a, b, strict=True))

                for n in nodes:
                    self._put(shape, n, prop, value, None if shape.stays else lambda cur: cur, plays=not live)

    @staticmethod
    def _beside(shape: Shape, tree) -> None:
        pairs = iter(shape.pairs)

        def walk(m) -> list:
            its = [next(pairs)] if m.points else []
            for k in m.kids:
                its += walk(k)
            still = next((p.node for p in its if not p.source.faded and not p.target.faded), None)
            for p in its:
                p.beside = p.beside or (still if p.passing else None)
            return its

        walk(tree)

    # -- where what a leaf draws more is drawn
    def _acts(self, item) -> list:
        """The ids of all that is in each object which `item` moves, fades, takes off or puts in an order: not of what it paints."""
        if (got := self._acting.get(id(item))) is None:
            got = self._acting[id(item)] = [frozenset(id(m) for m in self.compiler.lens.family(item, h)) for h in changed_by(item)]
        return got

    def _wholes(self, item, tree) -> list:
        """For each pair of the aligned `tree`, the objects of the script that it is in, or that it is itself: the innermost first."""
        real, copied, out = {id(m) for m in self.compiler.lens.family(item, tree.handle)} | {id(tree.handle)}, family.copies(tree), []

        def walk(m, above: tuple) -> None:
            above = (m.handle, *above) if id(m) not in copied and id(m.handle) in real else above
            if m.points:
                out.append(above)
            for k in m.kids:
                walk(k, above)

        walk(tree, ())
        return out

    def _alone_later(self, item, whole, h) -> list:
        """What does not begin before `item` and acts on `h`, or on some of `whole` with `h`, and not on all of it."""
        return [x for x in self.compiler.items if x is not item and not self.began(x, item)
                and any(id(h) in its and id(whole) not in its for its in self._acts(x))]

    def _aside(self, item, wholes: tuple, leaf, h, first: bool) -> tuple:
        """Where `item` draws more of an object, the first of `wholes`, those it is in, out of `leaf`, which draws for `h`: `(the node
        beside which that lies, in what holds this, whether it has to)`. None in the node of the leaf, with which it goes: only where
        nothing acts on `h` alone later, without the rest of the object, and `h` is of that. `first`: `leaf` comes after it."""
        whole, c, chain = wholes[0], self.compiler, _above(leaf)
        its = {id(m): m for m in c.lens.family(item, whole)}
        bare = first or id(h) not in its
        if not bare and (whole is h or whole.node is leaf or not (later := self._alone_later(item, whole, h))):
            return None, False
        above = next((x.node for x in wholes if x.node is not None and any(n is x.node for n in chain[1:])), None)
        if above is not None:
            by = next(n for n in chain if n.parent is above)
        else:
            its = {id(m): m for m in c.lens.family(item, wholes[-1])} if bare else its
            tops = {id(m.node) for m in its.values()} | {id(m.node) for s in self.all for m in s.carriers if id(m.carries) in its}
            by = next(n for n in reversed(chain) if id(n) in tops)
        if any(getattr(n, k, None) is not None for n in chain for k in (CARRIER, SEAT)) or not bare and (
                placed_by_layout(h) or effects.cast_by(h) or any(
                    _GOES_WITH & set(c.followed(n, item)) for n in chain[:next(k for k, n in enumerate(chain) if n is by) + 1]) or any(
                    id(h) in its for x in c.items if x is not item and self.began(x, item) and not self.over(x, item) for its in self._acts(x))):
            if bad := next((x for x in (self._alone_later(item, wholes[-1], whole) if bare else later) if bare or takes_off(x)), None):
                raise self._takes_along(bad, whole if bare else h, item)  # what only moves it is asked in `_stay_behind`
            return None, first
        return by if bare else self._last_beside(item, whole, h, by, lambda n: next(
            (x for x in _above(n) if x.parent is above), None) if above is not None else next((x for x in reversed(_above(n)) if id(x) in tops), None)), bare

    def _last_beside(self, item, whole, h, by, top):
        """`by`, which draws for `h`, or what else of the member of `whole` with `h` in it is drawn last: a part of that which is nothing
        now can be taken up again, under what comes after the member. `top(node)`: what of `node`'s owners lies beside `by`."""
        its = next((its for its in (m.get_family() for m in self._members(item, whole)[1]) if any(x is h for x in its)), ())
        return next((n for x in reversed(its) if x.node is not None and (n := top(x.node)) is not None and n.parent is by.parent), by)

    def _drawings_of(self, shape: Shape, whole, by, under: bool, bare: bool, after: dict) -> N.Node:
        """What holds the drawings of `whole` that lie over the node `by`, or `under` it: its own node, or one made for them beside
        that. `by` None: over all there is."""
        if not bare and whole.node is not None and by.parent is whole.node:
            return whole.node
        got = next((m for m in shape.carriers if m.carries is whole and m.by is by), None)
        if got is None:
            shape.carriers.append(got := _Drawings(shape, whole, by, under, bare))
            if shape.stays:
                self._carriers.setdefault(id(whole), []).append((shape, got))
            if by is not None and (up := by.parent) is not None and not _is_root(up):
                self._put_in(up, got.node, after)
                if under or up.children.index(by) > up.children.index(got.node):
                    up.children.remove(got.node)
                    up.children.insert(up.children.index(by) + (not under), got.node)
        return got.node

    def _put_in(self, under, node, after: dict) -> None:
        """`node` in `under`, over what `after` says was drawn last there: what an earlier change drew may come after it."""
        self.compiler._enroll(under)
        under.add(node)
        if under.children[-2:-1] != [was := after.get(id(under))]:
            under.children.insert(0 if was is None else under.children.index(was) + 1, under.children.pop())

    @staticmethod
    def _takes_along(item, h, play) -> DiagnosticError:
        return DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"{_said(item)} acts on {h!r} alone, and {_said(play)} drew more shapes out "
            "of it, which belong to the whole and would go with it here. Act on the whole, or write "
            "ReplacementTransform(x, y) for that change, and act on the parts of y", *item.site[:2])

    def carriers(self, handles) -> list[N.Node]:
        """The nodes that draw of `handles`, and of what they hold, what no leaf of them does."""
        its = {id(m) for h in handles for m in h.get_family()} if any(s.carriers for s in self.all) else ()
        return [m.node for s in self.all for m in s.carriers if id(m.carries) in its]

    def not_of(self, handles, nodes) -> list[Pair]:
        """What changes of shape draw inside `nodes`, which draw `handles`, that is not of these: it is of a whole that holds one."""
        if not self._parts:
            return []
        its = set().union(*(self._reach(h) for h in handles))
        within = lambda n: any(any(x is m for m in nodes) for x in _above(n))  # noqa: E731
        drawn, named = {id(p.node): p for of in self._parts.values() for p in of}, {id(h) for h in handles}

        def another(whole) -> bool:
            """Whether `whole` is not one of the named, nor what took the place of one."""
            return id(whole) not in named and any(id(m) in named for m in whole.get_family()) or not all(
                within(m.node) for m in whole._carriers())

        return [p for k, p in drawn.items() if k not in its and within(p.node) and another(p.shape.by.mobject)]

    @staticmethod
    def _end(end, at_end: bool) -> N.OutlineEnd:
        return N.OutlineEnd(leaf_of(end), at_end=at_end, point=end.point)

    def _place(self, pair: Pair) -> None:
        """`pair` among those its node draws, in time."""
        its, item = self._of.setdefault(id(pair.node), []), pair.shape.item
        k = len(its)
        while k and not self.began(play := its[k - 1].shape.item, item):
            if not self.began(item, play):
                raise self._both(play, item, pair.node)
            k -= 1
        its.insert(k, pair)

    def _at_once(self, shape: Shape) -> None:
        """Refuses an object that changes its shape and gives its place to another from one instant on."""
        item = shape.item
        if shape.stays:
            its = {id(n): n for n in (shape.taken(0) if shape.one else [p.node for p in shape.pairs if p.own])}
            others = [(s, n) for k, n in its.items() for s in self._sources.get(k, ())]
        elif shape.by._keeps_source():
            return
        else:
            its = {id(n): n for n in (shape.taken(0) if shape.one else [leaf_of(p.source) for p in shape.pairs]) if n is not None}
            for k in its:
                self._sources.setdefault(k, []).append(shape)
            others = [(p.shape, n) for k, n in its.items() for p in self._of.get(k, ()) if p.shape.stays and p.own]
        for s, n in others:
            if s.item is not item and not self.began(s.item, item) and not self.began(item, s.item):
                raise self._both(s.item, item, n)

    @staticmethod
    def _both(play, item, node) -> ShapeOrder:
        return ShapeOrder(
            "MANIM_FORM_UNSUPPORTED",
            f"{_said(play)} and {_said(item)} begin at once and both change the shape of {_name(node)}: one "
            "outline goes one way. Start one of them later, or change a copy" + (
                ": `ReplacementTransform(x.copy(), y)` goes there beside the other one, and leaves"
                if item._keeps_source() else ""), *item.site[:2])

    @staticmethod
    def own(node) -> int | None:
        """The value of `choice` by which `node` shows what it draws by itself; None where that one follows a value."""
        got, base = N.own_drawing(node), node.base("choice")
        if isinstance(base, Expr):  # a digit's slot, which may show nothing
            return None
        return int(base) if got is None and not node.clips("choice") else got

    def drawing(self, node, item) -> int | None:
        """The value of `choice` by which `node` shows what it draws when `item` begins (None: whatever it holds)."""
        its = self._of.get(id(node), ())
        for pair in self._begun(its, item):
            if pair.shape.stays or not self.over(pair.shape.item, item):
                return pair.after if pair.turn and self.over(pair.shape.item, item) else pair.choice
        return its[0].before if its and its[0].turn else self.own(node)

    def shows(self, node, item) -> float | None:
        """The value of `choice` with which `node`, whose shape changes, is drawn as `item` begins; None where no change says it."""
        its = self._of.get(id(node), ())
        for pair in self._begun(its, item):
            s = pair.shape
            if s.stays or not self.over(s.item, item):
                if pair.turn:
                    return float(pair.after if self.over(s.item, item) else pair.choice)
                gone = s.stays and self.over(s.item, item) and self._ends_as_nothing(pair)
                return self._nothing(node) if gone else float(pair.choice)
        own = None if not its else its[0].before if its[0].turn else self.own(node) if its[0].own else None
        return 0.0 if its and own is None else None if own is None else float(own)

    @staticmethod
    def _nothing(node) -> float:
        return -1.0 if isinstance(node, N.Glyph) and N.own_drawing(node) != 1 else 0.0

    def _look(self, pair: Pair):
        """How the outline is drawn: the target's fill rule, ends and corners from the first frame on, since the picture
        keeps them when the change is over; those of the source where the target has no stroke. None: as the node's."""
        source, target = (leaf_of(e) for e in (pair.source, pair.target))
        item, plain = pair.shape.item, PathSwitch([])
        look = list(self._drawn_as(next((n for n in (source, target) if isinstance(n, N._Path2D)), plain), item))
        if isinstance(target, N._Path2D):
            its = self._drawn_as(target, item)
            look[0] = its[0]
            if (self._held(target, "stroke_width", item) or (1.0,))[0] != 0:
                look[2] = its[2]
                if look[1] != its[1]:
                    look[1], look[3] = its[1], its[3]
        mine = pair.node if isinstance(pair.node, N._Path2D) else plain
        if getattr(mine, "dash", None) is None and look == [getattr(mine, k) for k in _LOOK]:
            return None
        return tuple(look)

    def _drawn_as(self, node, item) -> tuple:
        """The `_LOOK` of what `node` draws as `item` begins: its own, or that of the outline an earlier change gave it."""
        choice = self.drawing(node, item) if id(node) in self._of else None
        got = next((p.captured.look for p in self._of.get(id(node), ()) if not p.turn and p.choice == choice), None)
        return got or tuple(getattr(node, k) for k in _LOOK)

    def went(self, made: int) -> tuple:
        """How far the way of a change of shape goes in the scene, x and y, for what is written before that is known; `made`:
        the animation that is one, by its place among all that were made."""
        c = self.compiler
        item = next((it for it in c.items if it._made_seq == made), None)
        if item is None:
            return 0.0, 0.0
        c.plan(item)
        shape = next((s for s in self.all if s.item is item), None)
        if shape is None:
            return 0.0, 0.0
        if shape.went is None:
            shape.went = _held_way(shape.item)
            shape.went.found_at_build = True
        return tuple(shape.went.read("value", i) for i in range(2))

    def changing(self, node) -> list:
        """The animations that change what `node` draws."""
        return [p.shape.item for p in self._of.get(id(node), ())]

    def changed(self, node, item) -> bool:
        """Whether `node` keeps an outline that a change of shape before `item` gave it."""
        return any(p.shape.stays and (p.own or not p.turn) for p in self._begun(self._of.get(id(node), ()), item))

    def gave_its_own(self, node, items) -> bool:
        """Whether `node`, whose outline is computed from values, draws while `items` play one that a change of shape gave it."""
        from .mapped import _outline_of

        if not self._of.get(id(node)) or not any(isinstance(e, Expr) for e in _outline_of(node)):
            return False
        its = [play for play in (p.shape.item for p in self._of[id(node)] if p.shape.stays) if any(play is not x for x in items)]
        for play in its:
            for item in items:
                if self.began(item, play) and not self.over(item, play):
                    raise NotImplementedError(
                        f"{_said(play)} gives {_name(node)}, which is drawn from what {_said(item)} moves, a shape of its own while "
                        "that runs. Start it with that, or after it")
        return any(not self.began(item, play) for play in its for item in items)

    def by(self, node, item) -> Shape | None:
        """The change of shape `item` plays, where `node` draws it as a leaf of the object, or is what its way moves."""
        return next((s for s in self.all if s.item is item and (
            node in s.nodes or any(p.own and p.node is node for p in s.pairs))), None)

    def redraws(self) -> dict:
        """`node id -> the first change of shape that leaves it another outline than it was made with`."""
        return {nid: next(p.shape.item for p in its if p.shape.stays) for nid, its in self._of.items()
                if its[0].own and any(p.shape.stays for p in its)}

    def of_end(self, node):
        """An animation that changes the outline of `node`, or takes it as an end; None where there is none."""
        return next((s.item for s in self.all for p in s.pairs for n in (p.node, leaf_of(p.source), leaf_of(p.target))
                     if n is node), None)

    def captured(self) -> dict:
        """`id(interval) -> (node, what it takes over it)` of each outline."""
        out = {}
        for s in self.all:
            out.setdefault(id(s.clock.interval), []).extend((p.node, p.captured) for p in s.pairs)
        return out

    def ends(self) -> list:
        """The nodes the build captures outlines from, which the scene keeps, off, where nothing puts them on it."""
        return [n for s in self.all for n in self._captures(s)]

    @staticmethod
    def _captures(shape: Shape) -> list:
        return shape.reads if shape.one else [n for p in shape.pairs for d in (p.captured,) for n in (d.source.node, d.target.node, d.place) if n is not None]

    def touched(self, shape: Shape) -> set:
        """The ids of the nodes `shape` draws in or takes outlines from."""
        return {id(n) for n in (*shape.nodes, *(p.node for p in shape.pairs), *self._captures(shape))}

    def targets(self) -> set:
        """The ids of the nodes another object takes the form of."""
        return {id(n) for s in self.all if s.stays for n in (s.taken(1) if s.one else [p.captured.target.node for p in s.pairs]) if n is not None}

    def taken(self) -> dict:
        """`id(node) -> "source" or "target"` of what a change of shape begins or ends as."""
        out = {}
        for s in self.all:
            for p in s.pairs:
                for role in ("source", "target"):
                    if (n := leaf_of(getattr(p, role))) is not None:
                        out.setdefault(id(n), role)
            for k, role in enumerate(("source", "target")) if s.one else ():
                out.update({id(n): role for n in s.taken(k) if id(n) not in out})
        return out

    # -- writing -------------------------------------------------------------------------------
    def note(self, node, prop: str, again) -> None:
        """A clip the animation being compiled writes on `node.prop`; `again(node)` writes it on another."""
        leaf = node
        while isinstance(leaf, _PAINTS):
            leaf = leaf.parent
        if id(leaf) in self._parts and (prop in _SHARED or leaf is not node):
            self._written.append((self.compiler.current, again, leaf, prop, node))
        elif self._parts and prop in _GOES_WITH:
            self._moved.append((self.compiler.current, node, prop))

    def on_another(self, c: Change, node, prop: str) -> Change:
        """`c` for the `prop` of `node`, drawn beside the node it was made for: where it goes by the paint of that, by its own, once
        it has one."""
        if (given := self.as_the_whole(c, node, prop)) is not c or not self._has_paint or not self._goes_by_its_own(c):
            return replace(given, node=node, prop=prop)
        return replace(_reading(c, lambda p, k, held: node.read(p, k, captured=held)), node=node, prop=prop)

    @staticmethod
    def _goes_by_its_own(c: Change) -> bool:
        goes_by = c.value(X.param(0), tuple(X.param(i + 1) for i in range(getattr(type(c.node), c.prop).components)))
        return any(r.node is c.node for r in reads_in([x for x in goes_by if isinstance(x, Expr)]))

    def _as_after(self, c: Change, node, item) -> Change:
        """`c`, a paint by `item` of what `node` draws, where it goes by the paint it finds and begins as a change of that object's shape
        does: by the paint that the change gives it, as if it came after that."""
        pair = next((p for p in self._of.get(id(node), ()) if (p.shape.stays or p.own) and p.shape.item is not item and p.shape.last(p.index) == 1.
                     and not self.began(p.shape.item, item) and not self.began(item, p.shape.item)), None)
        if pair is None or not self._goes_by_its_own(c):
            return c
        by, follows = pair.shape.item, self.compiler.followed(node, pair.shape.item)

        def of_the_target(p, k, held):
            if p in follows or p not in PAINT:
                return node.read(p, k, captured=held)
            if p in _SEEN and pair.target.faded:
                return 0.
            value, number = self._drawn(pair.target, p, PAINT[p], by)
            if number is None and not pair.shape.stays:  # it begins with the other one's
                raise NotImplementedError(
                    f"{_said(item)} goes by the {p.replace('_', ' ')} of {_name(node)}, which {_said(by)} brings in, from where the other one's is, and what "
                    "it is by itself is known to the build alone. Give it the paint outright (`set_fill`, `set_stroke`), or play the two one after the other")
            return value[k] * (_ratio(self._shown(leaf_of(pair.target), by), self._host(pair)) if p in _SEEN else 1.)

        found: dict = {}  # as they are told now, before the change has written its own

        def once(*read):
            if read not in found:
                found[read] = of_the_target(*read)
            return found[read]

        out = _reading(c, once)
        self._goes_by_its_own(out)
        return out

    def _outlines(self, item, h) -> list:
        """The nodes that draw `h`, in the family's order, as `item` finds it, or as a change of shape that begins with `item` leaves it."""
        beside = next((v.by for v in self.makeup.of.get(id(h), ()) if v.by.stays and v.by.item is not item and not self.began(
            v.by.item, item) and not self.began(item, v.by.item)), None)
        if beside is None:
            return [m.handle.node for m in family.walked(self.tree(item, h, "it", lazy=True)) if m.points]

        def of(h) -> list:
            v = next((v for v in self.makeup.of.get(id(h), ()) if v.by is beside), None)
            if v is None:
                return [h.node] if h._has_own_points() else []
            return [h.node] * v.itself[1] + [n for m, there in v.parts if there for n in of(m)]

        return of(h)

    def as_the_whole(self, c: Change, node, prop: str) -> Change:
        """`c`, a paint of what an earlier change of shape gave other parts, with what `node` is given by all that these are, as the
        script's lines find it (`settled.Cut._by_the_whole`): each its colour of a gradient over them, a width that is the whole's."""
        item = self.compiler.current if len(c.by) != 1 else c.by[0]
        if item is None or prop not in PAINT or self._writing:
            return c
        if not (told := vars(item).get("_paints_as")):
            return self._as_after(c, node, item)
        if (ends := self._ends_of.get(id(item))) is None:
            ends = self._ends_of[id(item)] = {}
            for h, its in told:
                drawn = self._outlines(item, h)
                if len(drawn) == len(its):
                    ends.update((id(n), paints) for n, paints in zip(drawn, its, strict=True))
        end, to = ends.get(id(node), {}).get(prop), c.destination or ()
        if end is None or None in end:
            return self._as_after(c, node, item)
        return c if not any(isinstance(v, Expr) for v in to) and end == to else _ending(c, end)

    def write(self) -> None:
        """What each change of shape writes, after every animation's clips."""
        c = self.compiler
        self._shared()
        self._writing = True
        for shape in self.all:  # before these say themselves that they write outlines
            self._refuse_warps(shape)
            self._refuse_poses(shape)
        for shape in self.all:
            self._refuse_lost(shape)
            for pair in shape.pairs if shape.stays else ():  # who asks for its points finds they are not as made
                if pair.own:
                    c.authors.setdefault((id(pair.node), "geometry"), []).append(shape.item)
        for shape in self.all:
            c.current = shape.item
            if shape.one:
                shape.write()
                continue
            self._refuse_lights(shape)
            for pair in shape.pairs:
                d = pair.captured
                for role in ("source", "target"):
                    e = getattr(d, role)
                    if e.node is not None and not e.point:
                        setattr(d, role, replace(e, choice=self.drawing(e.node, shape.item)))
                d.look = self._look(pair)
            c.tween(shape.progress, "value", start=(0.0, 0.0), to=(1.0, 0.0), during=shape.clock)
            moved = len(self._moved)
            self._way(shape)
            self._stay_behind(moved)
            self._points(shape)
            if self._brief(shape):  # it is the target from the instant on
                for pair in shape.pairs:
                    pair.captured.source = pair.captured.target
            for pair in shape.pairs:
                if shape.by._repaints or not pair.own:
                    self._paint(shape, pair)
            if shape.by._repaints:
                self._cast(shape)
        c.current = None
        self._choices()
        self.stated = True
        for clip, by, during in self._aims:
            for name in ("start", "end", "expr"):
                if isinstance(v := getattr(clip, name), tuple):
                    setattr(clip, name, self.aimed(by, during, v))

    # -- what goes to a target ---------------------------------------------------------------------
    def aims(self, clip, by, during) -> None:
        """`clip` of the animations `by` may go by the box of what a replacement beside it puts on the screen."""
        if not self.stated:
            self._aims.append((clip, by, during))

    def aimed(self, by, during, values: tuple) -> tuple:
        """`values` of what `by` plays over `during`, where a box taken at its start is that of a replacement's target on
        its way (`label.animate.next_to(b)` beside `ReplacementTransform(a, b)`): of `b` as it will stand, not of what it
        draws then in the place of `a`."""
        if not self.stated or not any(s.drawer == "target" for s in self.all) or not any(isinstance(v, Expr) for v in values):
            return values

        def leaf(e):
            r = e.owner
            if e.op != X.Op.Read or not r.captured or not r.channel.endswith("_box") or r.drawing is not None:
                return None
            its = [n for n in _subtree(r.node) if isinstance(n, N.DRAWS)]
            ways, own, shapes = self._on_its_way(by, during), [], {}
            for n in its:
                way = next((w for w in ways if n in w[0].hidden or any(p.node is n for p in w[0].pairs)), None)
                if way is None or n in way[0].hidden or any(p.own and p.node is n for p in way[0].pairs):
                    own.append(n)
                    shapes[id(way)] = way
            if len(shapes) != 1 or (one := next(iter(shapes.values()))) is None:
                return None
            (shape, later), d = one, r.component % 3
            went = 0.0
            if (later or shape.jumps) and d < 2 and any(isinstance(x, Expr) or x for x in shape.apart):
                if r.frame is not None:
                    return None
                u, v, *_ = shape.shares(shape.progress.read("value", 0, captured=True), 0)
                x, y = X.replace_leaves(shape.apart, lambda e: X.read(replace(e.owner, captured=False)) if e.op == X.Op.Read else None)
                went = -(u * x - v * y) if d == 0 else -(u * y + v * x)
            pick = X.minimum if r.component < 3 else X.maximum
            which = r.channel.removesuffix("_box")
            return reduce(pick, [_edge(n, which, r.component, True, self.own(n), r.frame) for n in own]) - went

        return tuple(X.replace_leaves(values, leaf)) if any(isinstance(v, Expr) for v in values) else values

    def _on_its_way(self, by, during) -> tuple:
        """`(shape, whether it has gone a part of the way)` for each replacement whose target is on its way as `during`
        begins, but for those `by` plays or whose target it moves itself."""
        c, key = self.compiler, (tuple(map(id, by)), id(during))
        if key in self._ways:
            return self._ways[key]
        out = []
        for s in self.all:
            whole = s.clock.interval
            if s.drawer == "source" or any(w is s.item or c._holds(s.item, w) or c._holds(w, s.item) for w in by):
                continue
            its = c.item_of.get(id(during))
            if during is whole or its is not None and c._instant_of(its, "start") == c._instant_of(c.item_of[id(whole)], "start"):
                later = False
            elif (got := c._solved_pair(whole, during)) is None or not got[0][0] <= got[1][0] < got[0][1]:
                continue
            else:
                later = got[0][0] < got[1][0]
            above = {id(n): n for p in s.pairs for n in _above(p.node)}.values()
            if not any(w is x for n in above for prop in PLACING if hasattr(type(n), prop) for x in c.writers(n, prop) for w in by):
                out.append((s, later))
        self._ways[key] = tuple(out)
        return self._ways[key]

    def _refuse_lost(self, shape: Shape) -> None:
        """Refuses what changes an object, or what holds it, while a replacement of it runs, where that does not reach
        what stands in its place: it began before (`Lens._in_place` has the rest), or changes a part of it."""
        c, item = self.compiler, shape.item
        for target, source in () if shape.drawer == "source" else item.replaces():
            gone, kept = ([n for h in m.get_family() if h.node is not None for n in _subtree(h.node)] for m in (source, target))
            kept = {id(x) for n in kept for x in _above(n)}
            for n in {id(x): x for n in gone for x in _above(n) if id(x) not in kept and x is not c.core.root}.values():
                for prop in n.property_names().values():
                    for w in c.writers(n, prop):
                        if w is item or c._holds(w, item) or c._holds(item, w) or self.over(w, item) or self.over(item, w) \
                                or getattr(w, "_changes_shape", False) and not self.began(w, item):  # it comes there in its turn
                            continue
                        at_once = not self.began(w, item) and not self.began(item, w)
                        raise DiagnosticError(
                            "MANIM_FORM_UNSUPPORTED",
                            f"{_said(w)} changes the {prop} of {_name(n)}, and while it runs {_said(item)} puts "
                            f"{shape.by.target_mobject!r} in its place, which does not go on with that. Write "
                            f"`Transform(x, y)` there (x being {shape.by.mobject!r}, y {shape.by.target_mobject!r}): x "
                            "changes shape inside itself, whatever else it does. Or start the first "
                            f"{'' if at_once else 'together with it or '}after it, on the whole of what changes", *w.site[:2])

    def _refuse_warps(self, shape: Shape) -> None:
        """A warp stands on the outline it began on, and a change of shape draws another."""
        c, item = self.compiler, shape.item
        for n in {id(n): n for n in ([*shape.taken(0), *shape.taken(1)] if shape.one else [
                n for p in shape.pairs for n in (p.node, leaf_of(p.source), leaf_of(p.target))]) if n is not None}.values():
            for w in c.writers(n, "geometry"):
                if w is not item and not self.over(w, item) and not self.over(item, w):
                    raise DiagnosticError(
                        "MANIM_FORM_UNSUPPORTED",
                        f"{_said(w)} bends the outline of {_name(n)} while {_said(item)} changes its shape: one outline goes "
                        "one way. Play one after the other, `Sequential(...)`, or change into the bent shape, "
                        "`Transform(x, y.copy().apply_function(f))`", *w.site[:2])

    def _refuse_lights(self, shape: Shape) -> None:
        """What is drawn inside a leaf is as bright as that: refuses parts with no partner that would not be."""
        item, inside = shape.item, {id(p.node): p.leaves[0] for its in self._parts.values() for p in its if p.inside}
        inside.update((id(p.node), p.leaves[0]) for p in shape.pairs if p.inside)
        if not any(id(p.node) in inside for p in shape.pairs) or not any(map(self._bright, shape.pairs)):
            return

        def held(n):
            return 1.0 if n is None else self._held(n, "brightness", item) or (id(n),)

        def lit(pair) -> tuple:
            return tuple(held(leaf_of(e)) for e in (pair.source, pair.target))

        by = {id(p.node): p for p in shape.pairs}
        for p in shape.pairs:
            if (leaf := inside.get(id(p.node))) is None:
                continue
            of = by.get(id(leaf))
            if lit(p) != (lit(of) if of is not None else (held(leaf),) * 2):
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{_said(item)}: the parts of {shape.by.target_mobject!r} or of {shape.by.mobject!r} differ in brightness, and "
                    "one of them that has no partner is drawn inside another, as bright as that. " + (
                        "Write `ReplacementTransform(x, y)`, where each part is y's own, or give them one brightness"
                        if shape.stays else "Give them one brightness, or fade from one to the other"), *item.site[:2])

    def _refuse_poses(self, shape: Shape) -> None:
        """What the outlines are taken in is the pose of what draws them, as the change begins. One that an accent or an entrance
        gives for the moment would leave them off by as much when it is over. Notes whether something turns or sizes them where
        each has a time of its own (`Shape.posed`)."""
        c, item = self.compiler, shape.item
        for n in {id(n): n for node in (shape.nodes if shape.one else [p.node for p in shape.pairs]) for n in _above(node)}.values():
            for w in c.moves.of.get(id(n), ()):
                if w.item is item or getattr(w.item, "_changes_shape", False) or c._holds(w.item, item) or (
                        got := c._solved_pair(w.interval, shape.clock.interval)) is None:
                    continue
                ((a, b), (start, end)), (lo, hi) = got, w.change.window
                if a + lo * (b - a) < start < a + hi * (b - a) and mapped.ends_as_it_starts(w.change) and \
                        not mapped.ends_as_it_starts(w.change, (start - a) / (b - a)):
                    raise DiagnosticError(
                        "MANIM_FORM_UNSUPPORTED",
                        f"{_said(w.item)} moves, turns or sizes {_name(n)} for a moment, and {_said(item)} begins while it does: "
                        "what that ends as would be off by as much when the first is over. Start the change with it, "
                        f"`.at(first.start)`, or after it", *item.site[:2])
                if shape.staggered and w.change.prop != "translation" and a < end and start < b:
                    shape.posed = True
                    if a > start or any(self.began(item, s.item) and c._solved_pair(s.clock.interval, shape.clock.interval)[0][0] < end
                                        for p in shape.pairs for s in (p.shape for p in self._of.get(id(p.node), ()) if p.shape is not shape)):
                        raise DiagnosticError(
                            "MANIM_FORM_UNSUPPORTED",
                            f"{_said(w.item)} turns or sizes {_name(n)} while its parts go to the shape of another one after the other "
                            f"({_said(item)}, lag_ratio=), and " + ("begins amid that, when there is no middle of the whole that it could go "
                            "about" if a > start else "another change of its shape begins amid that") + ". Leave out lag_ratio, or start "
                            "what turns or sizes it with that change", *w.item.site[:2])

    def _shared(self) -> None:
        """What an animation writes on a leaf that has a part with no partner it writes on that too, where it acts on what
        that belongs to."""
        from palladion.mobject.animate import fills

        c, taken = self.compiler, self._written
        self._written, had = [], set(c.properties.written)
        for its in self._parts.values():
            for pair in its:  # as many colours in a gradient as the leaf's
                if len(pair.leaves) == 1 and gradients.takes_gradients(pair.leaves[0]):
                    gradients.alike(pair.node, pair.leaves[0])
        fill = {(id(item), id(leaf)) for item, _, leaf, prop, _ in taken if prop == "fill_opacity"}
        filled: dict[int, bool] = {}  # pair id -> whether it has a fill, for what gives an opacity to what has one
        for item, again, leaf, prop, node in taken:  # (grows: what is written on a part goes on to those drawn beside it)
            view = self._view(item, leaf) if prop in ("fill_opacity", "stroke_opacity") else {}
            for pair in self._parts[id(leaf)]:
                if prop == "brightness" and pair.inside or item is pair.shape.item or self.began(item, pair.shape.item) or not self._holds(item, pair.node):
                    continue
                on = pair.node
                if pair.turn:
                    c.current = item
                    pair.paint(item, again, leaf, prop, node, bool(view.get("_as_filled")))
                    continue
                if len(pair.leaves) > 1:
                    if leaf is not pair.leaves[-1] or node is not leaf:
                        continue
                elif node is not leaf:
                    on = dict(zip(map(id, gradients.nodes_of(leaf)), gradients.nodes_of(on), strict=True))[id(node)]
                c.current, self._has_paint = item, self.began(pair.shape.item, item)
                has = filled.get(id(pair), pair.target.handle is None or fills(pair.target.handle))
                if view.get("_as_filled"):
                    if prop == "stroke_opacity" and has and (id(item), id(leaf)) not in fill:
                        again(on, "fill_opacity")
                    elif prop == "fill_opacity" and not has:
                        continue
                elif prop == "fill_opacity" and "_unfilled" in view:
                    filled[id(pair)] = not view["_unfilled"]
                again(on)
                if id(pair.node) in self._parts:
                    taken.append((item, again, pair.node, prop, on))
        c.properties.make_one(c, but=had)
        self._stay_behind()
        c.current = None

    @staticmethod
    def _view(item, leaf) -> dict:
        """What the chain `item` plays, if it does, records of the object that `leaf` draws."""
        views = getattr(getattr(getattr(item, "target", item), "_views", None), "views", {})
        return next((vars(v) for v in views.values() if any(n is leaf for n in (v._real.node, *v._real._paint_nodes()))), {})

    # -- a part of an object that is acted on alone
    def _reach(self, h, item=None) -> frozenset:
        """The ids of the nodes that changes of shape draw beside the leaves of `h`, for `item` as it finds `h`."""
        key = id(h), id(item)
        if (got := self._reached.get(key)) is not None:
            return got
        out, seen, stack = set(), set(), [h]
        if item is not None:
            try:
                at = [self.tree(item, h, "it", lazy=True)]
                while at:
                    m = at.pop()
                    stack.append(m.handle)
                    at += m.kids
            except DiagnosticError:  # said where it matters
                pass
        while stack:
            x = stack.pop()
            if id(x) not in seen:
                seen.add(id(x))
                if isinstance(x, _Drawn):
                    out.add(id(x.node))
                if isinstance(x, _Drawings):
                    out |= {id(n) for n in _subtree(x.node) if n.type_name == "Unpaired"}
                    continue
                now, of = [m for m in members_now(x) if not isinstance(m, _Drawings)], self.compiler.lens.origin(x)
                stack += now  # and of what it was made of ever, but the members that it holds no longer
                stack += [m for then in (of, *vars(of).get("_stood", ())) for v in self.makeup.of.get(id(then), ())
                          for m, _ in self.makeup.regrouped(v, now)]
        got = self._reached[key] = frozenset(out)
        return got

    def _holds(self, item, node) -> bool:
        """Whether `item` acts on an object that `node`, what a change of shape draws beside a leaf, belongs to."""
        its = getattr(item, "mobjects", None)
        return not its or any(id(node) in self._reach(h, item) for h in its)

    def _stay_behind(self, since: int = 0) -> None:
        """What a change of shape of a group drew beside a leaf is the group's. An animation that moves the leaf's
        object alone leaves it where it is: it goes the way back inside the leaf that holds it."""
        if not self._moved[since:]:
            return
        c, done = self.compiler, set()
        within: dict[int, list] = {}  # id of a node -> what is drawn in it beside a leaf
        for p in (p for its in self._parts.values() for p in its):
            for x in _above(p.node.parent):
                within.setdefault(id(x), []).append(p)
        drawn = {id(p.node) for its in self._parts.values() for p in its}
        for item, n, prop in self._moved[since:]:
            for p in within.get(id(n), ()):
                if (id(item), id(n), id(p.node)) in done or item is p.shape.item or self.began(item, p.shape.item) or \
                        self._holds(item, p.node):
                    continue
                if any(id(x) in drawn and not self._holds(item, x) for x in takewhile(lambda x: x is not n, _above(p.node.parent))):
                    continue  # that one goes the way back, and this one with it
                done.add((id(item), id(n), id(p.node)))
                props = {q for i, x, q in self._moved[since:] if i is item and x is n}
                clips = [x for x in n.clips("translation") if c.item_of.get(id(x.interval)) is item]
                if props != {"translation"} or len(clips) != 1 or any(
                        w is not item and not self.over(w, item) and not self.over(item, w)
                        for x in _above(n) for q in PLACING for w in c.writers(x, q)):
                    raise self._takes_along(item, item.mobjects[0], p.shape.item)
                (leaf, up), held = (p.node.parent, n.parent), clips[0].interval
                if up is c.core.root or up is None or up.type_name == "Scene":
                    up = None

                def back(_, cur, leaf=leaf, up=up, n=n):
                    from palladion.mobject.lowering import _solve

                    d = [n.read("translation", k, captured=True) - n.read("translation", k) for k in range(3)]
                    if up is not None:
                        d = [sum(up.read_world(4 * j + k, captured=True) * d[j] for j in range(3)) for k in range(3)]
                    W = [[leaf.read_world(4 * j + k, captured=True) for k in range(3)] for j in range(3)]
                    return tuple(x + y for x, y in zip(cur, _solve(W, d)))

                c.current = item
                c.change(Change(p.node, "translation", back), held)

    def _until(self, shape: Shape, node, prop: str, leaf, but=()):
        """The interval over which `shape` writes `node.prop`, up to where another begins that writes it, those of `but`
        left out: the clock's own, a shorter one, or None where another has it from the start. `leaf`: `node`, or whose
        gradient it is in."""
        c, whole = self.compiler, shape.clock.interval
        mine = None

        def frames(iv):
            nonlocal mine
            if mine is None:
                if (got := c._solved_pair(whole, whole)) is None:
                    return None
                mine = got[0]
            return c._interval_frames(iv, c._solved)

        stop = None  # (frame, interval)
        its = node.clips(prop) if frames(whole) is None else c.clips_about(node, prop, *mine)
        clips = [clip for clip in its if not any(clip is x for x in but)]
        others = [clip.interval for clip in clips if clip.interval is not whole and id(clip.interval) not in self._begins]
        if any(clip.interval is whole for clip in clips):
            return None
        its = self._of.get(id(leaf), ())
        after = next((k for k in range(len(its) - 1, -1, -1) if its[k].shape is shape), None)
        if after is None:
            others += [p.shape.clock.interval for p in its if self.began(shape.item, p.shape.item)]
        else:  # they lie in time: the next one
            others += [p.shape.clock.interval for p in its[after + 1:after + 2]]
        for iv in others:
            span = frames(iv)
            if span is None:
                w = c.item_of.get(id(iv))
                if w is None or w is shape.item or not (c.before(w, shape.item) or c.before(shape.item, w)):
                    return None
                continue
            (start, end), (a, b) = span, mine
            if start == end == a == b and not (w := c.item_of.get(id(iv))) is shape.item and w is not None and not (
                    c.before(w, shape.item) or c.before(shape.item, w)):
                return None  # neither takes time: what is given beside the change stays
            if start >= b or end <= a or start == end == a:
                continue
            if start <= a:
                return None
            if stop is None or start < stop[0]:
                stop = start, iv
        if stop is None:
            return whole
        during = c.core.beat(0, min=0, max=T.Flicks(2**63 - 1), weight=0, label="change of shape", site=shape.item.site)
        for point, at in ((whole.start, during.start), (stop[1].start, during.end)):
            c.core.constrain(point, at, lo=0, hi=0, label="change of shape", site=shape.item.site)
        c.__dict__.setdefault("_span_frames", {})[id(during)] = (mine[0], stop[0])
        c.item_of[id(during)] = shape.item
        return during

    def _put(self, shape: Shape, node, prop: str, value, finish=None, leaf=None, plays=False, whole=None, times=None,
             end=None, **kw) -> None:
        """`node.prop` by `value(the animation's own progress, the value at its start)`, as far as it is this one's.
        `plays`: an accent, which leaves the property as it found it, plays on what this makes of it, where the value it
        has without this change is known. Where only as much as `times` is there of the part, it plays on `whole`, what the
        value is of all of it."""
        c = self.compiler
        accents = self._accents(shape, node, prop) if plays else []
        during = shape.clock.interval if prop == "translation" else self._until(
            shape, node, prop, leaf or node, [clip for *_, clip, _ in accents])
        if during is None:
            if shape.drawer == "target" and self._begun_with(shape, node, prop):  # it goes on from what is seen, the source's
                step = self._instant(shape)
                self._begins.add(id(step))
                c.change(Change(node, prop, lambda p, cur: value(0.0, cur)), step)
            return
        entire = during is shape.clock.interval
        if accents:
            start, stop = c._solved_pair(during, during)[0]
            accents = [x for x in accents if x[0] < stop]  # one that comes later plays on what comes then
        its = tuple(self._of_clip(clip) for *_, clip, _ in accents)
        course = _Course(shape, lambda p, cur: self._from_start(shape, value(p, cur)), its, times, end)
        if plays:
            self._courses.setdefault((id(node), prop), []).append(course)
        if not accents:
            def at(p, cur):
                return value(shape.clock.progress(p) if entire else shape.moving, cur)

            change = Change(node, prop, at, finish=finish if entire else None, **kw)
            if prop in PLACING:
                shape.item._moved[id(node)] = node, {prop: change}
            c.change(change, during)
            return
        if (own := self._stood(course, node, prop)) is None:
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(its[0])} plays on the {prop} of {_name(node)} while {_said(shape.item)} changes it, from what only the "
                "build knows here: start it after the change, or give the object that paint by a number before", *its[0].site[:2])
        here, point = start, during.start
        base = course.value(shape.moving, own) if times is None else self._from_start(shape, whole(shape.moving, own))
        for a, b, clip, alone in accents:
            if here < a:
                self._piece(shape, node, prop, course.value, own, point, clip.interval.start, (here, a))
            here, point = max(here, b), clip.interval.end
            self._rebase(shape, node, clip, alone, base, times and times(shape.moving),
                         course.value(self._gone_by(shape, stop), own) if b >= stop else None)
        if here < stop:
            self._piece(shape, node, prop, course.value, own, point, during.end, (here, stop))

    def _of_clip(self, clip):
        """The animation that wrote `clip`."""
        got = self.compiler.properties.over.get(id(clip))
        return got[1] if got is not None else self.compiler.item_of[id(clip.interval)]

    def _gone_by(self, shape: Shape, frame: int) -> float:
        """The progress of `shape` as `frame` begins."""
        clock = shape.clock
        a, b = self.compiler._solved_pair(clock.interval, clock.interval)[0]
        return float(clock.progress(1.0 if frame >= b else max(0.0, (frame - a) / (b - a))))

    def _stood(self, course: _Course, node, prop: str) -> tuple | None:
        """What `node.prop` is as the change of `course` begins, without the accents that play then: numbers, or what an earlier
        change makes of it by then; None where that is not known here."""
        if not course.known:
            course.known = True
            over = [got for got in self.compiler.properties.over.values() if got[0][1] is node and got[0][0].prop.name == prop and any(
                got[1] is x for x in course.beside)]
            course.own = over[-1][3] if over else self._held(
                node, prop, course.shape.item, course.beside) or self._amid(course, node, prop)
        return course.own

    def _amid(self, course: _Course, node, prop: str) -> tuple | None:
        """The same where the last to change it is an earlier change of shape, on its way still or ended under an accent."""
        c, its = self.compiler, self._courses[id(node), prop]
        if not (k := its.index(course)) or (id(node), prop) in c.__dict__.get("_stepped", ()):
            return None
        last, whole = its[k - 1], its[k - 1].shape.clock.interval
        if (got := c._solved_pair(whole, course.shape.clock.interval)) is None:
            return None
        (start, _), (at, _) = got
        for clip in node.clips(prop):
            if id(clip) in self._plays or id(clip) in self._edits or c.item_of.get(id(clip.interval)) is last.shape.item or clip.interval is whole:
                continue
            span = c._interval_frames(clip.interval, c._solved)
            if span is None or start <= span[0] < at and not _comes_back(clip):
                return None  # what came after it has the property
        gone = self._gone_by(last.shape, at)
        if last.end is not None and gone == 1.0:
            return last.end
        own = self._stood(last, node, prop)
        return None if own is None else tuple(last.value(gone, own))

    def _from_start(self, shape: Shape, values) -> tuple:
        """`values` with what they read as `shape` begins held from there, for a clip that starts later or before."""
        c = self.compiler

        def leaf(e):
            if e.op != X.Op.Read or not e.owner.captured:
                return None
            if (got := self._kept.get((id(shape), id(e)))) is None:
                t = Tracker(type_name="Paint")
                t.site = shape.item.site
                c.change(Change(t, "value", lambda p, cur: (e, 0.0), by=(shape.item,)), self._instant(shape))
                c.moves.trackers.append(t)
                got = self._kept[id(shape), id(e)] = e, t
            return got[1].read("value", 0)

        return tuple(X.replace_leaves(values, leaf)) if any(isinstance(v, Expr) for v in values) else tuple(values)

    def _begun_with(self, shape: Shape, node, prop: str) -> bool:
        """Whether another animation of `node.prop` starts on the frame where `shape` does."""
        c, whole = self.compiler, shape.clock.interval
        return not self._brief(shape) and any(
            clip.interval is not whole and id(clip.interval) not in self._begins and not clip.additive
            and (got := c._solved_pair(whole, clip.interval)) is not None and got[0][0] == got[1][0] < got[1][1]
            for clip in node.clips(prop))

    def _accents(self, shape: Shape, node, prop: str) -> list:
        """`(first frame, last, clip, alone)` of what plays on `node.prop` while `shape` runs and leaves it as it found it;
        `alone(its progress, what it plays on)`."""
        c, whole, out = self.compiler, shape.clock.interval, []
        its = node.clips(prop)
        if (solved := c.__dict__.get("_solved")) is not None and (frames := c._interval_frames(whole, solved)) is not None:
            its = c.clips_about(node, prop, *frames)
        for clip in its:
            if clip.additive or clip.release or id(clip.interval) in self._begins or c._frames(need=False) is None \
                    or (got := c._solved_pair(whole, clip.interval)) is None:
                continue
            (start, end), (a, b) = got
            if a < end and start < b and a < b and (alone := self._alone(clip, start)) is not None:
                out.append((a, b, clip, alone))
        return sorted(out, key=lambda x: x[0])

    def _alone(self, clip, frame: int):
        """What the accent `clip` makes of what it plays on; None where it leaves something else, or began with something that
        does and that is not over by `frame`."""
        if id(clip) in self._plays:
            return self._plays[id(clip)][1]
        if (got := self.compiler.properties.over.get(id(clip))) is not None:
            return got[4] if got[2] <= frame else None
        return _said_by(clip) if _comes_back(clip) else None

    def _piece(self, shape: Shape, node, prop: str, value, own, start, end, frames) -> None:
        """What the change makes of `node.prop` from the point `start` to `end`; `own` None: of what it finds there."""
        c, site = self.compiler, shape.item.site
        during = c.core.beat(0, min=0, max=T.Flicks(2**63 - 1), weight=0, label="change of shape", site=site)
        for point, at in ((start, during.start), (end, during.end)):
            c.core.constrain(point, at, lo=0, hi=0, label="change of shape", site=site)
        c.__dict__.setdefault("_span_frames", {})[id(during)] = frames
        c.item_of[id(during)] = shape.item
        c.change(Change(node, prop, lambda p, cur: value(shape.moving, cur if own is None else own)), during)

    def _rebase(self, shape: Shape, node, clip, alone, base: tuple, times, last: tuple | None) -> None:
        """Plays the accent `clip` on `base` where it played on the value it found, from where `shape` begins, by as much as
        `times` of it, and leaves `last`, where that is known."""
        before = _said_by(clip) if id(clip) in self._plays or id(clip) in self.compiler.properties.over else None

        def fn(p, *cur):
            out = alone(p, base)
            if times is not None:
                out = tuple(v * times for v in out)
            if before is not None:  # what an earlier one makes of it until this one begins
                out = tuple(X.where(shape.moving > 0.0, v, x) for v, x in zip(out, before(p, cur), strict=True))
            return out

        self._plays.pop(id(clip), None)
        new = self._rewrite(node, clip, fn, last)
        self._plays[id(new)] = new, alone

    def _rewrite(self, node, clip, fn, last: tuple | None):
        """`fn` in the place of what the animation of `clip` writes, which leaves `last`, where that is known; the clip of it."""
        c, name = self.compiler, clip.prop.name
        n = node.clips(name).index(clip)
        c._exprs(node.progress(name, fn, during=clip.interval, site=clip.site))
        node.put_clip_for(clip)
        rec = c.written[id(node), name]
        rec[n] = (*rec[n][:2], None if last is None else lambda cur: last, None)
        return node.clips(name)[n]

    def _share(self, pair: Pair, prop: str):
        """`times(the change's progress)`, how much there is of the part that `pair` draws by the opacity `prop`: it comes, or
        goes, or was on its way in an earlier change. None where all of it is there throughout."""
        shape, c, leaf = pair.shape, self.compiler, leaf_of(pair.source)
        first, last = 0.0 if pair.source.faded else 1.0, 0.0 if pair.target.faded else 1.0
        its = self._courses.get((id(leaf), prop), ()) if first and leaf is not None else ()
        if its and its[-1].times is not None and (got := c._solved_pair(
                its[-1].shape.clock.interval, shape.clock.interval)) is not None:
            by, start, at = its[-1].shape, got[0][0], got[1][0]
            taken = [clip for clip in leaf.clips(prop) if id(clip) not in self._plays and id(clip) not in self._edits
                     and c.item_of.get(id(clip.interval)) is not by.item and id(clip.interval) not in self._begins
                     and (span := c._interval_frames(clip.interval, c._solved)) is not None and start < span[0] < at]
            if not taken and not self.over(by.item, shape.item):
                first = float(its[-1].times(self._gone_by(by, at)))

                def times(p):
                    r = shape.at(p, pair.index)
                    return X.maximum((1.0 - r) * first + r * last, 0.0)
                return times
        if first == last:
            return None
        return (lambda p: X.maximum(shape.at(p, pair.index), 0.0)) if last else (
            lambda p: X.maximum(1.0 - shape.at(p, pair.index), 0.0))

    def _goes(self, pair: Pair, prop: str, value, times) -> bool:
        """The opacity `prop` of a part of which `times` is there, where animations have a hand in it that leave it another, or play
        on what only the build knows: what they make of it, by as much as there is of the part. False: none has, or not in a
        way known here. `value`: what the change makes of it without them."""
        shape = pair.shape
        c, node, whole, others = self.compiler, pair.node, shape.clock.interval, []
        if c._frames(need=False) is None:
            return False
        for clip in node.clips(prop):
            if clip.interval is whole or id(clip.interval) in self._begins or c.item_of.get(id(clip.interval)) is shape.item:
                continue
            if (got := c._solved_pair(whole, clip.interval)) is None:
                return False
            (start, end), (a, b) = got
            if a < end and start < b and a < b:
                if clip.kind not in ("tween", "progress") or clip.additive or clip.release:
                    return False
                others.append((a, b, clip))
        its = self._courses.setdefault((id(node), prop), [])
        course = _Course(shape, lambda p, cur: self._from_start(shape, value(p, cur)), tuple(self._of_clip(x) for *_, x in others), times)
        if not others or all(self._alone(clip, start) is not None for *_, clip in others) and (
                self._stood_with(its, course, node, prop) is not None):
            return False
        its.append(course)
        others.sort(key=lambda x: x[0])
        (start, stop), last = c._solved_pair(whole, whole)[0], whole.end
        for other in self._of.get(id(node), ()):  # the next change of shape goes on from what it finds
            if (got := c._solved_pair(whole, other.shape.clock.interval)) is not None and start < got[1][0] < stop:
                stop, last = got[1][0], other.shape.clock.interval.start

        def there(captured: bool):
            out = None
            for x in its:
                p = x.shape.progress.read("value", 0, captured=captured)
                now = 1.0 if x.times is None else x.times(p)
                out = now if out is None else X.where(p > 0.0, now, out)
            return out

        def as_if_whole(v):
            return X.where(there(True) > 0.0, v / X.where(there(True) > 0.0, there(True), 1.0), 0.0)

        def goes_on(p, cur):
            return (as_if_whole(cur[0]) * there(False),)

        here, point = start, whole.start
        for a, b, clip in others:
            if here < a and here < stop:
                self._piece(shape, node, prop, goes_on if here > start or pair.target.faded else value, None, point,
                            clip.interval.start, (here, min(a, stop)))
            here, point = max(here, b), clip.interval.end
            alone = self._edits.pop(id(clip))[1] if id(clip) in self._edits else self._alone(clip, start) or _said_by(clip)

            def fn(p, v, alone=alone):
                (out,) = alone(p, (as_if_whole(v),))
                return out * there(False)

            self._plays.pop(id(clip), None)
            new = self._rewrite(node, clip, fn, None)
            self._edits[id(new)] = new, alone
        if here < stop:
            self._piece(shape, node, prop, goes_on, None, point, last, (here, stop))
        return True

    def _stood_with(self, its: list, course: _Course, node, prop: str) -> tuple | None:
        """`_stood` of a `course` that is not yet one of `its`."""
        its.append(course)
        try:
            return self._stood(course, node, prop)
        finally:
            its.remove(course)

    # -- the way ---------------------------------------------------------------------------------
    def _way(self, shape: Shape) -> None:
        """The move of the object from the source's place to the target's: on top of its other moves, and holding the way
        of an earlier change of it where that has come."""
        from palladion.mobject.lowering import _solve, member_frame

        item, c = shape.item, self.compiler
        there = shape.by._stays_there
        apart, stands = (None, False) if not shape.nodes or not there and (shape.staggered and not shape.posed or self._brief(shape) and not (
            shape.one and shape.lands)) else self._apart(shape)
        if there:  # the outlines have the way left out, and nobody goes it
            apart = None
        what = type(item).__name__
        # What begins at this instant reads where the object stands, and so does what follows a part of it: `b` is put in
        # the other one's place first.
        beside = () if apart is None or shape.drawer == "source" else [w for n in shape.nodes for w in self._beginning(n, item)]
        if beside and not stands:
            raise ShapeOrder(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(beside[0])} begins with {_said(item)}, and moves {shape.by.target_mobject!r} from where it finds "
                "it: in the place of the other one, which only the build knows here. Start one of the two later",
                *item.site[:2])
        if self._in_a_hand(shape) or apart is not None and self._comes_round(shape):
            self.round.add(id(shape.clock.interval))
        carried = {} if apart is None or shape.drawer == "source" else self._carried(shape)
        jumps = bool(beside or carried)
        shape.apart, shape.jumps = (None if carried else apart) or (0.0, 0.0), jumps
        shape.way = None if shape.staggered else apart and tuple(X.read(replace(x.owner, captured=False)) if isinstance(x, Expr) else x for x in apart)
        if shape.went is not None and apart is not None and not any(isinstance(x, Expr) for x in apart):
            shape.went.value = apart
        turns = {id(p.node): p.index for p in shape.pairs} if apart is not None and shape.staggered else {}
        if turns and (carried or shape.drawer == "source" and any("translation" in c.followed(n, item) for n in shape.nodes)):
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(item)} takes the parts of {shape.by.mobject!r}, of which a value places some, to the shape of another one after the "
                "other (lag_ratio=), and something turns or sizes them meanwhile: the way there would turn with them. Leave out lag_ratio, or "
                "turn and size it before or after", *item.site[:2])
        taken_there = id(shape.clock.interval) in self.round  # from where it stood before it is put there
        for pair in shape.pairs if jumps else ():
            with_it = next((carried[id(n)] for n in _above(pair.node) if id(n) in carried), (False, False))
            pair.captured.source = replace(pair.captured.source, move=tuple(
                0.0 if there else v for v, there in zip(pair.captured.source.move if taken_there else (), with_it)))
        for node in shape.nodes:
            earlier = None
            if self._in_time.holds(its := self._movers[id(node)]):
                earlier = next((s.item for s in self._begun(its, item)), None)
            for s in () if earlier else its:
                if self.began(s.item, item) and (earlier is None or self.began(earlier, s.item)):
                    earlier = s.item
            along = across = None
            stood = (None, None, None)
            follows = shape.drawer == "source" and "translation" in c.followed(node, item)
            if follows:  # along each axis on which a value places it, it stands where that puts it, and changes there
                follows = [isinstance(x, Expr) for x in node.base("translation")]
                follows = follows if any(follows) else [True] * 3
            if apart is not None and not (follows and all(follows[:2])):
                x, y = apart
                with_it = carried.get(id(node), (False, False))  # what it follows takes it along, from where that is drawn
                x, y = (0.0 if there else v for v, there in zip((x, y), with_it))
                if any(with_it):
                    stood = tuple(node.read("translation", k, captured=True) if there else None
                                  for k, there in enumerate((*with_it, False)))
                frame = member_frame(node, True, what, shape.by.mobject)
                along = (x, y, 0.0) if frame is None else _solve(frame[0], (x, y, 0.0))
                if shape.by._path_arc():
                    across = (-y, x, 0.0) if frame is None else _solve(frame[0], (-y, x, 0.0))
                if follows:
                    along, across = (v and tuple(0.0 if f else x for f, x in zip(follows, v, strict=True)) for v in (along, across))
            if follows and (apart is None or len(shape.nodes) > 1) and not of_itself(item):
                self._rest_on(shape, node, follows)

            def value(p, cur, along=along, across=across, stood=stood, index=turns.get(id(node), 0)):
                if along is None:
                    return cur
                u0, v0, u1, v1 = shape.shares(p, index)
                u, v = (u1, v1) if shape.drawer == "source" else (-u0, -v0)
                out = tuple(c + u * a if at is None else c - u * (at - c) for c, a, at in zip(cur, along, stood))
                return out if across is None else tuple(c + v * a for c, a in zip(out, across))

            finish = None if shape.stays else lambda cur: cur
            if along is not None and jumps and stood[:2] == (None, None):
                c.change(Change(node, "translation", lambda p, cur, v=along: tuple(x - y for x, y in zip(cur, v)), adds=True),
                         self._instant(shape))
                at, finish = value, None

                def value(p, cur, at=at, v=along):
                    return tuple(x + y for x, y in zip(at(p, cur), v))
            if along is not None or earlier is not None and not self.over(earlier, item):
                self._put(shape, node, "translation", value, finish, adds=True, stops=earlier)
        for pair in shape.pairs if turns else ():
            self._in_its_time(shape, pair, turns, apart)

    def _in_its_time(self, shape: Shape, pair: Pair, turns: dict, apart: tuple) -> None:
        """What the way of `pair`, which has a time of its own, is ahead of that of the node that takes it along; `turns`: the pair that
        a node goes with."""
        from palladion.mobject.lowering import _solve, _world_linear

        node, moves = pair.node, {id(n) for n in shape.nodes}
        if id(node) in moves or (host := next((n for n in _above(node)[1:] if id(n) in moves or id(n) in turns), None)) is None:
            return
        (x, y), first = apart, turns.get(id(host), 0)
        along, across = (_solve(_world_linear(node.parent, False), (*v, 0.0)) for v in ((x, y), (-y, x)))

        def value(p, cur):
            (*_, u, v), (*_, s, t) = shape.shares(p, pair.index), shape.shares(p, first)
            return tuple(c + (u - s) * a + (v - t) * b for c, a, b in zip(cur, along, across))

        self._put(shape, node, "translation", value, None if shape.stays else lambda cur: cur, adds=True)

    def _rest_on(self, shape: Shape, node, follows) -> None:
        """On the axes of `follows` a value says where the middle of `node` is, whatever the target's is: its outlines change
        about their own middle there, not about that of all that changes."""
        from palladion.mobject.lowering import _solve, member_frame

        pairs = [p for p in shape.pairs if any(n is node for n in _above(p.node))]
        sides = self._sides(pairs)
        if not all(sides) or (far := self._far([x.values() for x in sides], shape.item, lambda: self._instant(shape))) is None:
            return
        frame = member_frame(node, False, type(shape.item).__name__, shape.by.mobject)
        for p in pairs:
            end = p.captured.target
            ways = [(*far[0], 0.0), (*(end.move or (0.0, 0.0)), 0.0)]
            own, all_ = ways if frame is None else (_solve(frame[0], x) for x in ways)
            move = [a if f else b for f, a, b in zip(follows, own, all_, strict=True)]
            if frame is not None:
                move = [sum((frame[0][k][i] * move[k] for k in range(3)), 0.0) for i in range(2)]
            p.captured.target = replace(end, move=tuple(move[:2]))

    @staticmethod
    def _sides(pairs) -> list[dict]:
        """What draws the sources and the targets of `pairs`, but for what comes or goes: `id(node) -> (object, node)` for each."""
        return [{id(n): (e.handle, n) for p in pairs if not ((e := getattr(p, role)).faded or e.point)
                 and (n := leaf_of(e)) is not None} for role in ("source", "target")]

    @staticmethod
    def _carried(shape: Shape) -> dict:
        """`id(node) -> (whether x, whether y)` goes the way already, by something else of the object that it follows."""
        from .mapped import _apart, _Moved

        its = [n for n in shape.nodes if any(isinstance(x, Expr) for x in n.base("translation"))]
        if not its or len(shape.nodes) < 2:
            return {}
        moves = {id(n): (n, {"translation": Change(n, "translation", lambda p, cur: tuple(x + 1.0 for x in cur))})
                 for n in shape.nodes}
        tries = [_Moved(moves, lambda n, prop: n.base(prop), (), seed) for seed in range(4)]
        out = {id(n): [any(k) for k in zip(*(_apart(*t.both(n.base("translation"), but=n))[:2] for t in tries))] for n in its}
        return {k: with_it for k, with_it in out.items() if any(with_it)}

    def _comes_round(self, shape: Shape) -> bool:
        """Whether a part of an end is placed by what this change moves or redraws: the build takes both ends as they
        stood before it (`mapped._Before`)."""
        mine, seen = {id(n) for n in shape.nodes} | {id(p.node) for p in shape.pairs}, set()

        def placed(n) -> bool:
            return any(follows(m, prop) for m in _above(n) for prop in PLACING if hasattr(type(m), prop))

        def follows(n, prop) -> bool:
            if (key := (id(n), prop)) in seen:
                return False
            seen.add(key)
            base = n.base(prop)
            for r in reads_in([x for x in (base if isinstance(base, tuple) else (base,)) if isinstance(x, Expr)]):
                if r.captured:
                    continue
                if id(r.node) in mine or r.channel == "property" and follows(r.node, r.node.property_names()[r.property]):
                    return True
                if r.channel != "property" and (any(id(m) in mine for m in _above(r.node)) or placed(r.node)
                                                or r.channel != "world" and any(
                                                    id(m) in mine or placed(m) for m in _subtree(r.node))):
                    return True
            return False

        return any(placed(n) for n in self._captures(shape))

    @staticmethod
    def _in_a_hand(shape: Shape) -> set:
        """The ids of the things in figures' hands (`rig.holding`) that draw it. A hand may be on the thing itself, and has it where that is: so where it stands
        goes by the outlines that are taken from there."""
        return {id(of) for node in (shape.nodes if shape.one else [p.node for p in shape.pairs]) for n in _above(node) if (of := vars(n).get("_lent")) is not None}

    def lent(self) -> frozenset:
        """The things in figures' hands that take another shape at some time."""
        return frozenset().union(*map(self._in_a_hand, self.all))

    def _brief(self, shape: Shape) -> bool:
        """Whether `shape` takes no time: there is no way then, only the outline it leaves."""
        c, iv = self.compiler, shape.clock.interval
        return id(iv) in c.brief or (got := c._solved_pair(iv, iv)) is not None and got[0][0] == got[0][1]

    def _beginning(self, node, item) -> tuple:
        """The other animations that begin with `item`, none of them before it, and move `node`, or what holds it."""
        return tuple({id(w): w for n in _above(node) for w in self._starting(n, PLACING, item) if not self.compiler.before(w, item)}.values())

    def _starting(self, node, props, item) -> tuple:
        """The other animations that begin with `item` and write one of `node`'s `props`."""
        c = self.compiler
        its = [w for prop in props for w in c.writers(node, prop) if w is not item]
        return () if not its or (at := self._first(item)) is None else tuple(
            {id(w): w for w in its if self._first(w) == at}.values())

    def _first(self, item) -> int | None:
        """The frame on which `item` begins, where the solve is read."""
        if id(item) not in self._firsts:
            c = self.compiler
            if (solved := c.__dict__.get("_solved")) is None:
                return None
            frames = c._interval_frames(self._interval(item), solved)
            self._firsts[id(item)] = None if frames is None else frames[0]
        return self._firsts[id(item)]

    def _instant(self, shape: Shape):
        """The instant at which `shape` begins."""
        at = self._instant_of(shape.clock.interval, shape.item)
        if self._in_a_hand(shape):  # what it reads is where the hand has the thing, whether or not its frame is known by then
            self.round.add(id(at))
        return at

    def _instant_of(self, whole, item):
        """The instant at which `whole`, of `item`, begins."""
        c = self.compiler
        at = c.core.beat(0, label="change of shape", site=item.site)
        c.core.constrain(whole.start, at.start, lo=0, hi=0, label="change of shape", site=item.site)
        c.item_of[id(at)], c.turns[id(at)] = item, (item, .01)
        c.brief.add(id(at))
        if (got := c._solved_pair(whole, whole)) is not None:
            c.__dict__.setdefault("_span_frames", {})[id(at)] = (got[0][0], got[0][0])
        return at

    def _apart(self, shape: Shape, lay: bool = True) -> tuple | None:
        """`(how far the middle of the target lies from the source's as the change begins, taken off the outlines, or None
        where that is nowhere; whether the target's is known here)`. `lay`: takes it off the outlines."""
        if shape.one:
            return shape.far(lay)
        sides = self._sides(shape.pairs)
        if not all(sides):
            return None, False
        if (far := self._far([side.values() for side in sides], shape.item, lambda: self._instant(shape), shape.went, lay)) is None:
            return (math.inf, math.inf), False
        apart, held, known = far
        if apart is held and max(map(abs, apart)) < NOWHERE:
            return None, True
        role, sign = ("target", 1.0) if shape.drawer == "source" else ("source", -1.0)
        for pair in shape.pairs if lay else ():
            d = pair.captured
            setattr(d, role, replace(getattr(d, role), move=tuple(sign * x for x in apart)))
        return held, known

    def _far(self, sides, item, at, way=None, lay: bool = True, dims: int = 2) -> tuple | None:
        """`(how far the middle of the second of `sides`, leaves each, lies from the first's as `item` begins; that, for what is
        captured from then on; whether the second's is known here)`. What only the build knows is written once, for all that goes
        by it, over the instant `at()`; without `lay` that gives None. `dims`: 2 of what lies in one plane, 3 with the depth."""
        known = [self._middle_known(side, item, REACH, dims) for side in sides]
        if all(m is not None for m in known):
            apart = tuple(float(b - a) for a, b in zip(*known, strict=True))
            return apart, apart, True
        if not lay:
            return None
        ways, during = [way or _held_way(item), *(_held_way(item) for _ in range(dims - 2))], at()
        ends = [m or self._middle(side, item, True, REACH, dims) for m, side in zip(known, sides)]
        apart = (*(b - a for a, b in zip(*ends, strict=True)), 0.0)
        for k, way in enumerate(ways):
            self.ways[id(way)] = way
            self.compiler.change(Change(way, "value", lambda p, cur, its=apart[2 * k:2 * k + 2]: its), during)
        return *(tuple(ways[i // 2].read("value", i % 2, captured=captured) for i in range(dims)) for captured in (False, True)), known[1] is not None

    def beside_the_way(self, item, its: set, node, over: bool) -> tuple | None:
        """`(how far the change of shape `item` takes the middle of `its`, in x, y and z; what of that no way of `node` goes, `(how far, the
        shares of it at a progress of the item)` for each that has a progress of its own; its clock; whether it takes no time)`. `its`: the
        ids of the nodes of something that `item` changes or (`over`) puts in another's place, and `node` one of them. None: it draws
        nothing of that."""
        c, role = self.compiler, "target" if over else "source"
        shapes = [s for s in self.all if s.item is item]
        def of(p) -> bool:
            return (n := leaf_of(getattr(p, role))) is not None and any(id(x) in its for x in _above(n))

        pairs = [p for s in shapes for p in s.pairs if of(p)]
        if pairs and all(of(p) or getattr(p, role).faded for s in shapes for p in s.pairs):  # all of it: with what is not there yet, or no more
            pairs = [p for s in shapes for p in s.pairs]
        shares = None
        if (one := next((s for s in shapes if s.one), None)) is not None and any(x is n for x in _above(node) for n in one.nodes):
            return one.way or (0.0, 0.0), (), one.clock, self._brief(one)
        if pairs:
            shape = pairs[len(pairs) // 2].shape
            clock, brief = shape.clock, self._brief(shape)
            sides, dims = self._sides(pairs), 2
            whole = len(shapes) == 1 and len(pairs) == len(shape.pairs)
            if shape.by is not item and self.compiler.lens.swaps(item):  # of what has no partner the pairs say nothing
                whole, sides = False, self._swapped(item)
            way = shape.way if shape.way is not None and any(x is n for x in _above(node) for n in shape.nodes) else None

            shares = [lambda p, pair=pair: pair.shape.shares(p, pair.index)[2:] for pair in (
                pairs if any(p.shape.staggered for p in pairs) else pairs[len(pairs) // 2:][:1])]
        else:
            clock, whole, way = c.clock(item), False, None
            brief = (got := c._solved_pair(clock.interval, clock.interval)) is not None and got[0][0] == got[0][1]
            sides = self._swapped(item)

            shares = [lambda p: (item.alpha(p), 0.0)]
            dims = 2 + in_space(n for side in sides for _, n in side.values())
        way = way and (*way, 0.0)[:dims]
        if not all(sides):
            return None if way is None else (way, (), clock, brief)
        if whole and way is not None:
            return way, (), clock, brief
        far, *_ = self._far([side.values() for side in sides], item, lambda: self._instant_of(clock.interval, item), dims=dims)
        beyond = far if way is None else tuple(a - b for a, b in zip(far, way, strict=True))
        if len(shares) == 1:
            nowhere = all(not isinstance(x, Expr) and abs(x) < NOWHERE for x in beyond)
            return far, () if nowhere else [(beyond, shares[0])], clock, brief
        # Each pair takes its part of the way in its own time: how far it goes itself, where that is known here.
        parts, most = [self._goes_itself(p, item) for p in pairs], 16
        parts = [(0.0, 0.0)] * len(pairs) if None in parts else parts  # an outline goes its way in its plane
        rest = [x - sum(part[k] for part in parts) / len(parts) for k, x in enumerate(beyond)]
        parts = [tuple((part[k] + rest[k]) / len(parts) for k in range(2)) for part in parts]
        lots = [range(k * len(parts) // most, (k + 1) * len(parts) // most) for k in range(most)] if len(parts) > most else [
            range(k, k + 1) for k in range(len(parts))]
        return far, [(tuple(sum(parts[i][k] for i in lot) for k in range(2)), shares[lot[len(lot) // 2]]) for lot in lots], clock, brief

    def _swapped(self, item) -> list[dict]:
        """`_sides` of all that `item` puts another in the place of, and of that other one."""
        ((source, target),) = self.compiler.lens.swaps(item)
        return [{id(m.handle.node): (m.handle, m.handle.node) for m in self._leaves(item, h)} for h in (source, target)]

    def _goes_itself(self, pair: Pair, item) -> tuple | None:
        """How far the middle of what `pair` draws goes by `item`, in numbers; None where that is not known here."""
        its = [(e.handle, n) if not (e.faded or e.point) and (n := leaf_of(e)) is not None else None for e in (pair.source, pair.target)]
        known = [None if x is None else self._middle_known([x], item, REACH) for x in its]
        return None if None in known else tuple(float(b - a) for a, b in zip(*known, strict=True))

    def _leaves(self, item, handle) -> list:
        """What draws of `handle` as `item` finds it."""
        out, stack = [], [self.tree(item, handle, "it", lazy=True)]
        while stack:
            m = stack.pop()
            out += [m] if m.points and m.handle.node is not None else []
            stack += m.kids
        return out

    def _points(self, shape: Shape) -> None:
        """An end that is a point lies in the middle of what its object draws itself, without what this change draws in it."""
        for pair in shape.pairs:
            for role in ("source", "target"):
                e, end = getattr(pair, role), getattr(pair.captured, role)
                if not end.point or end.node is None:
                    continue
                its = [(e.handle, end.node)]
                at = self._middle_known(its, shape.item) or self._middle(its, shape.item, False)
                setattr(pair.captured, role, replace(
                    end, node=None, move=tuple(m - x for m, x in zip(end.move or (0.0, 0.0), at, strict=True))))

    def _middle(self, leaves, item, captured: bool, reach: float = math.inf, dims: int = 2) -> tuple:
        out = []
        for d in range(dims):
            lo, hi = (reduce(pick, [_edge(n, "anchor", d + side, captured, self.drawing(n, item) if _outlined(n) else None) for _, n in leaves])
                      for pick, side in ((X.minimum, 0), (X.maximum, 3)))
            if reach < math.inf:
                lo, hi = (X.minimum(X.maximum(x, -reach), reach) for x in (lo, hi))
            out.append((lo + hi) * 0.5)
        return tuple(out)

    def _middle_known(self, leaves, item, reach: float = math.inf, dims: int = 2) -> tuple | None:
        """The middle of the box of `leaves` as `item` begins, where they stand then as the script made them; of what of
        the box lies within `reach`."""
        with steady():
            return self._middle_of(leaves, item, reach, dims)

    def _middle_of(self, leaves, item, reach: float, dims: int) -> tuple | None:
        import numpy as np

        c, rows = self.compiler, []
        for h, node in leaves:
            if _outlined(node) and (node.clips("geometry") or self.drawing(node, item) != self.own(node) or self.own(node) is None):
                return None
            n, beside = node, self._beginning(node, item)
            while n is not None and n is not c.core.root and n.type_name != "Scene":
                if (time := getattr(n, CARRIER, None)) is not None:
                    if c.carriers.begun(time, item):  # what it goes along with says where it stands, once all is written
                        return None
                    n = n.parent
                    continue
                follows = c.followed(n, item)
                for prop in PLACING:
                    if not hasattr(type(n), prop):
                        continue
                    if prop in follows:  # a value from a line on is written after this
                        return None
                    base = n.base(prop)
                    base = base if isinstance(base, tuple) else (base,)
                    if any(isinstance(x, Expr) for x in base):
                        return None
                    if n.clips(prop) and self._held(n, prop, item, beside) != tuple(map(float, base)):
                        return None
                n = n.parent
            try:
                groups = h._placed_groups(True)
            except Exception:  # noqa: BLE001 -- a box only the build knows
                return None
            for points, offset in groups:
                points = np.asarray(points)
                if points.dtype == object or any(isinstance(x, Expr) for x in offset):
                    return None
                if len(points):
                    rows.append(points + [x or 0.0 for x in offset])
        if not rows:
            return None
        points = np.concatenate(rows)[:, :dims]
        if dims > 2 and points[:, 2].any() and any(map(is_flat, (n for _, n in leaves))):  # the build says where that is drawn
            return None
        return tuple(float(x) for x in (points.min(axis=0).clip(-reach, reach) + points.max(axis=0).clip(-reach, reach)) / 2)

    # -- the paint ---------------------------------------------------------------------------------
    def _host(self, pair: Pair) -> dict:
        """The opacity that what draws `pair` has from its node and the owners of that, as the change begins (`_shown`)."""
        holds = pair.node if pair.own else pair.leaves[-1] if pair.aside and pair.leaves else pair.node.parent
        return self._shown(holds, pair.shape.item, "draws" if pair.shape.stays else "takes over")

    def _paint(self, shape: Shape, pair: Pair) -> None:
        """The paint of `pair`'s node from one end's to the other's, each as it is drawn when the change begins, its
        opacity and its owners' with it."""
        c, item, node = self.compiler, shape.item, pair.node
        own = shape.drawer if pair.own else None
        followed = c.followed(node, item)
        host = self._host(pair)
        seen = {}
        for role in ("source", "target"):
            e = getattr(pair, role)
            seen[role] = 0.0 if e.faded else None if role == own else _ratio(self._shown(leaf_of(e), item), host)
        for prop, k in (*PAINT.items(), *[("brightness", 1)] * self._shines(pair)):
            live = prop in followed
            if live and shape.drawer == "source":
                continue  # it goes by its value
            ends, known, again = [], [], False
            for role in ("source", "target"):
                e = getattr(pair, role)
                value, number = self._drawn(e, prop, k, item)
                if role == own and e.by is not None:  # one that is nothing begins as what it is a copy of is, not as it was last
                    mine = self._drawn(replace(e, handle=e.by), prop, k, item)
                    if again := prop not in _SEEN and (number is None or mine[1] != number):
                        ends.append(value)
                        known.append(number)
                        continue
                    value, number = mine
                share = seen[role] if prop in _SEEN else None
                if not isinstance(share, Expr) and share == 0.0:
                    value = number = (0.0,)
                elif share is not None:
                    value = (value[0] * share,)
                    number = None if number is None or isinstance(share, Expr) else (number[0] * share,)
                if role == own:
                    value = node.base(prop) if live else None
                    value = value if value is None or isinstance(value, tuple) else (value,)
                ends.append(value)
                known.append(None if live else number)
            if not pair.own:
                self._begin(shape, node, prop, known[0], ends[0])
            times = self._share(pair, prop) if prop in _SEEN and not live else None
            if known[0] is not None and known[0] == known[1] and not again:
                continue

            def value(p, cur, ends=ends):
                r = shape.at(p, pair.index)
                a, b = (cur if v is None else v for v in ends)
                return tuple((1.0 - r) * x + r * y for x, y in zip(a, b, strict=True))

            def entire(p, own, ends=ends, times=times):  # what it is of all of a part that comes or goes
                if pair.source.faded or pair.target.faded and times(0.0) == 1.0:
                    return own if (v := ends[pair.source.faded]) is None else v
                t = times(p)
                return tuple(X.where(t > 0.0, v / X.where(t > 0.0, t, 1.0), 0.0) for v in value(p, own))

            if times is not None and not pair.source.faded and self._goes(pair, prop, value, times):
                continue
            self._put(shape, node, prop, value, None if shape.stays or not pair.own else lambda cur: cur,
                      plays=not live, whole=entire, times=times, end=known[1] if shape.stays and shape.last(pair.index) == 1.0 else None)
        if gradients.takes_gradients(node):
            self._gradients(shape, pair, own)

    @staticmethod
    def _shines(pair: Pair) -> bool:
        """Whether `pair`'s node says how bright it is: not what a leaf holds, which shines as that does."""
        return not pair.inside and Shapes._bright(pair)

    @staticmethod
    def _bright(pair: Pair) -> bool:
        return any(n.clips("brightness") or isinstance(v := n.base("brightness"), Expr) or v != 1
                   for e in (pair.source, pair.target) if (n := leaf_of(e)) is not None)

    def _gradients(self, shape: Shape, pair: Pair, own: str | None) -> None:
        """What the gradients of `pair`'s node hold, from one end's to the other's."""
        c, item = self.compiler, shape.item

        def value(n, prop) -> tuple:
            return self._held(n, prop, item, self._starting(n, (prop,), item)) or tuple(n.read(prop, k, captured=True) for k in range(getattr(type(n), prop).components))

        for part in gradients.PARTS:
            sides = [None if role == own else leaf_of(e) or self._drawn(e, f"{part}_color", 3, item)[0]
                     for role, e in (("source", pair.source), ("target", pair.target))]
            for n, prop, *at in gradients.ends(pair.node, part, *sides, value):
                if live := prop in c.followed(n, item):
                    if shape.stays:
                        continue
                    base = n.base(prop)
                    at = [(base if isinstance(base, tuple) else (base,)) if v is None else v for v in at]
                known = [None if v is None or any(isinstance(x, Expr) for x in v) else tuple(map(float, v)) for v in at]
                if not pair.own:
                    self._begin(shape, n, prop, known[0], at[0])
                elif None in at and not live:
                    known[at.index(None)] = self._held(n, prop, item)
                if known[0] is not None and known[0] == known[1]:
                    continue

                def mixed(p, cur, at=at):
                    r = shape.at(p, pair.index)
                    a, b = (cur if v is None else v for v in at)
                    return tuple((1.0 - r) * x + r * y for x, y in zip(a, b, strict=True))

                self._put(shape, n, prop, mixed, None if shape.stays or not pair.own else lambda cur: cur, leaf=pair.node,
                          plays=not live, end=known[1] if shape.stays and shape.last(pair.index) == 1.0 else None)

    def _begin(self, shape: Shape, node, prop: str, number, value) -> None:
        """A child's paint as the change begins, before any other animation of it."""
        if number is not None:
            setattr(node, prop, number if len(number) > 1 else number[0])
            return
        step = self._instant(shape)
        self._begins.add(id(step))
        node.progress(prop, lambda p, *cur: value, during=step, site=shape.item.site)

    def _held(self, node, prop: str, item, beside: tuple = ()) -> tuple | None:
        """What `node`'s `prop` is as `item` begins, where that is a number known here: what an updater leaves is not,
        whose steps are written after this."""
        c = self.compiler
        stepped = (id(node), prop) in c.__dict__.get("_stepped", ())
        return None if stepped else c.held(node, prop, at=item, alongside=beside, frame=self._first(item))

    def _drawn(self, end, prop: str, k: int, item) -> tuple:
        """`(value, number)`: an end's `prop` as the change begins, a number or a read held from there, and the number
        where it is known."""
        from palladion.morph.family import style_of

        node = leaf_of(end)
        if node is None:
            v = 1.0 if prop == "brightness" else style_of(end.handle)[prop]
            v = tuple(map(float, v)) if isinstance(v, tuple) else (float(v),)
            return v, v
        number = self._held(node, prop, item, self._starting(node, (prop,), item))
        return number or tuple(node.read(prop, i, captured=True) for i in range(k)), number

    def _shown(self, node, item, host: str = "") -> dict:
        """What `node`'s opacity and its owners' come to as `item` begins: `node id -> number or read`, those of 1 left out.
        `host`: those of what draws the change, where one is on its way or follows a value then. An object that "draws" its
        own change goes on fading, so its opacity is what it has without that; and what "takes over" shows the other
        one's paint, as much of it as goes on being shown of itself, and no more than there is."""
        out, c = {}, self.compiler
        while node is not None and node is not c.core.root and node.type_name != "Scene":
            held = self._held(node, "opacity", item)
            if held is None and host == "draws":
                held = (1.0 if isinstance(base := node.base("opacity"), Expr) else float(base),)
            if held != (1.0,):
                out[id(node)] = held[0] if held is not None else node.read("opacity", captured=True)
                if held is None and host:
                    out[id(node)] = X.maximum(out[id(node)], node.read("opacity"))
            node = node.parent
        return out

    # -- the boxes that are read ----------------------------------------------------------------------
    def copied(self, node, copy, copies: dict) -> None:
        """`copy` stands for `node` in what an instant reads (`mapped._Before`), as `copies` say of others."""
        self._copies[id(copy)] = node, copies

    def stands_by(self, node, item):
        """The leaf by which `node` stands where it has become nothing, as `item` finds it, or None."""
        its = self._gone.get(id(node), (None, ()))[1]
        return next((leaf for s, leaf in reversed(its) if item is None or self.began(s.item, item)), None)

    def made(self, node):
        """`node`, or what it is a copy of."""
        return self._copies.get(id(node), (node,))[0]

    def bind_boxes(self) -> None:
        """A leaf that has become nothing stands, in the box of what it belongs to, where the first leaf does, which
        always draws something. And what is placed by the box of an object (`x.always.next_to(eq)`) follows a part
        that comes or goes by as much as is seen of it, from the nearest part that stays: the box would go to where
        nothing is seen otherwise, and jump."""
        only = self.compiler.only  # one frame: a part that comes later, or has gone, is in no box of it
        coming = {id(its[0].node): its for its in self._of.values() if any(p.passing for p in its)}
        parts = {id(p.node): p.node for s in self.all if s.stays for p in s.pairs if not p.own and (
            only is None or id(p.node) in only.reached.nodes)}
        ones = [s for s in self.all if s.one and s.stage is not None and (only is None or id(s.stage) in only.reached.nodes)]
        if not coming and not self._gone and not parts and not ones:
            return
        from palladion.mobject.animate import RoleBox

        from .view import replace_reads

        holders = {id(m.node) for s in self.all for m in s.carriers}
        above, made = {id(n) for its in coming.values() for n in _above(its[0].node)}, self.made

        items = {item._made_seq: item for item in self.compiler.items} if self._gone or parts else {}
        known: dict = {}

        def lost(node, r) -> list:
            """What draws `node`, `(it, its choice as nothing, in time (a change, the leaf to stand by from there))`, where all
            of that becomes nothing: the letters of an equation. Of an edit's box, what is so as that begins."""
            at = items.get(r.by) if isinstance(r, RoleBox) else None
            if (got := known.get((id(node), id(at)))) is None:
                its, got = [node] if isinstance(node, N.DRAWS) else [n for n in _subtree(node) if isinstance(n, N.DRAWS)], []
                for n in its:
                    nothing, by = self._gone.get(id(made(n)), (None, ()))
                    if at is not None:
                        by = [x for x in by if self.began(x[0].item, at)][-1:]
                    if not by or not n.drawings and not getattr(n, "switched", False) and N.own_drawing(n) == 1:  # (a copy of what no change had drawn by then)
                        got = []
                        break
                    got.append((n, nothing, by))
                known[id(node), id(at)] = got
            return got

        def edge(node, r, seen=(), box=None):
            alone, box = box is not None, node.read_box(
                r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame) if box is None else box
            if not (its := lost(node, r)):
                return box
            copies, seen, out = self._copies.get(id(node), (None, {}))[1], (*seen, *(id(n) for n, *_ in its)), None
            by = {id(s): (s, leaf) for _, _, at in reversed(its) for s, leaf in at if id(leaf) not in seen}  # the first letter's, for each
            for s, leaf in sorted(by.values(), key=lambda x: self.all.index(x[0])) if len(by) > 1 else by.values():
                leaf = copies.get(id(leaf), leaf)
                if id(leaf) not in seen and (r.frame is None or any(n is r.frame for n in _above(leaf))):
                    there = unless(node, leaf, r, copies, whole(leaf, r, seen))
                    out = there if out is None else X.where(s.progress.read("value", 0, captured=r.captured) > 0.0, there, out)
            if out is None:
                return box
            for n in () if alone else [n for n in _subtree(node) if isinstance(n, N.DRAWS) and id(n) not in seen]:
                out = X.where(X.eq(n.read("choice", captured=r.captured), self._nothing(made(n))), out, least(r)(out, edge(n, r, seen)))
            for n, nothing, _ in its:
                out = X.where(X.eq(n.read("choice", captured=r.captured), nothing), out, box)
            return out

        def unless(node, leaf, r, copies, there):
            """`there`, the edge of the box of `leaf`, by which `node` stands, which is not of the object whose box `r` is: that
            has none of it while another part of its own is there."""
            if not isinstance(r, RoleBox):
                return there
            carriers = [m.node for m in r.group._carriers()]
            others = {id(made(n)) for m in carriers for n in map(parts.get, beside(m, r))}
            its = {id(n): n for m in carriers for n in _subtree(m) if isinstance(n, N.DRAWS) and id(n) not in others}
            if len(its) < 2 or id(made(leaf)) in its:
                return there
            far = _FAR if r.component < 3 else -_FAR
            for k, n in its.items():
                n = copies.get(k, n)
                if n is node:
                    continue
                if not (gone := lost(n, r)):
                    return X.lift(far)
                there = X.where(X.eq(n.read("choice", captured=r.captured), gone[0][1]), there, far)
            return there

        def whole(node, r, seen=()):
            """The edge of the box of `node` with what is drawn beside its leaves, but for what is not that object's whose
            box `r` is."""
            if not (others := beside(node, r)) and id(made(node)) not in holders:  # (one of these may hold nothing seen, and has no box then)
                return edge(node, r, seen)
            its = [n for n in _subtree(node) if id(n) not in others and id(n) not in seen and isinstance(n, N.DRAWS)]
            none = X.lift(_FAR if r.component < 3 else -_FAR)
            return reduce(least(r), [there(n, r, edge(n, r, seen, alone(n, r) if n.children else None)) for n in its] or [none])

        def there(n, r, bound):
            """The edge `bound` of `n`, which has none where that is there for a while only."""
            return bound if n.children or not any(not p.own for p in self._of.get(id(made(n)), ())) else X.where(
                X.eq(n.read("choice", captured=r.captured), 0.0), _FAR if r.component < 3 else -_FAR, bound)

        def leaf(e):
            r = e.owner
            if e.op != X.Op.Read or not r.channel.endswith("_box") or r.drawing is not None:
                return None
            pick = least(r)
            if ones and (under := self._box_of_one(r, ones, pick)) is not None:
                return under
            others, more = beside(r.node, r), hangs(r)
            if not isinstance(r, RoleBox) or not r.attachment or r.captured or id(r.node) not in above:
                out = whole(r.node, r) if others or id(made(r.node)) in holders or self._gone and lost(r.node, r) else e
                for n in more:
                    out = X.where(X.eq(n.read("choice", captured=r.captured), 0.0), out, pick(out, edge(n, r, (), alone(n, r) if n.children else None)))
                return None if out is e else out
            out = []
            for n in _subtree(r.node):
                if not isinstance(n, N.DRAWS) or id(n) in others:
                    continue
                bound = itself(n, r)
                for p in self._of.get(id(n), ()):
                    share = p.shape.at(p.shape.moving, p.index)
                    if p.beside is not None:
                        share = X.minimum(X.maximum(share if p.source.faded else 1.0 - share, 0.0), 1.0)
                        near = itself(p.beside, r)
                        bound = X.where(share <= 0.0, near, X.where(share >= 1.0, bound, near * (1.0 - share) + bound * share))
                    elif p.leaves:  # before it is there, what it comes out of
                        bound = X.where(p.shape.moving > 0.0, bound, itself(p.leaves[-1], r))
                out.append(bound)
            return reduce(pick, out)

        def least(r):
            return X.minimum if r.component < 3 else X.maximum

        def beside(node, r) -> set:
            """The ids of what is drawn beside the leaves of `node` and is not of the object whose box `r` is."""
            if not parts or not isinstance(r, RoleBox):
                return set()
            reach, copies = self._reach(r.group), self._copies.get(id(node), (None, {}))[1]
            return {id(n) for k in parts if k not in reach for n in (copies.get(k, parts[k]),) if any(x is node for x in _above(n))}

        def hangs(r) -> list:
            """What is of that object and hangs elsewhere (an object that had no leaf), once."""
            if not parts or not isinstance(r, RoleBox):
                return []
            whole = r.group if r.holds is None else r.holds
            carriers = [m.node for m in whole._carriers()]
            if r.holds is None and made(r.node) is not carriers[0]:
                return []
            reach, copies = self._reach(whole), self._copies.get(id(r.node), (None, {}))[1]
            more = [copies.get(k, n) for k, n in parts.items() if k in reach and not any(x is y for x in _above(n) for y in carriers)]
            return [n for n in more if r.frame is None or any(x is r.frame for x in _above(n))]

        def itself(n, r):
            """The edge of `n`'s box, without what a change of shape draws beside it, which has one of its own."""
            return edge(n, r, (), alone(n, r) if any(id(made(x)) in self._of for x in n.children) and self.own(n) is not None else None)

        def alone(n, r):
            """The edge of the box of what `n` draws itself, whichever outline that is."""
            def of(k):
                return n.read_box(r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame, drawing=k)

            blank = isinstance(n, PathSwitch) and not n.alternates  # it draws nothing but what changes of shape do
            out, choice = X.lift(_FAR if r.component < 3 else -_FAR) if blank else of(self.own(n)), n.read("choice", captured=r.captured)
            its, at = self._of.get(id(made(n)), ()), items.get(r.by) if isinstance(r, RoleBox) else None
            last = max((p.choice for p in its), default=0) + len(n.drawings) - len(made(n).drawings)  # a copy: those of its instant
            for p in its:
                if p.choice <= last and (at is None or not self.began(at, p.shape.item)):  # an edit finds none that comes later
                    out = X.where(X.eq(choice, float(p.choice)), of(p.choice), out)
            return out

        replace_reads(self.compiler.core.root, leaf)

    def _box_of_one(self, r, ones: list, pick):
        """A side of the box of what holds an object that goes over as one shape (`as_one`): while it does, from the side of what it was to
        that of what it becomes, as each has it at rest. The outline under way has many more anchors than the two."""
        copies, its = self._copies.get(id(r.node), (None, {}))[1], _subtree(r.node)
        ids, out = {id(n) for n in its}, None
        for s in ones:
            room = copies.get(id(s.room), s.room)
            if id(room) not in ids or (side := s.edge(r, copies, pick)) is None:
                continue
            inside = {id(n) for t in s.nodes for n in _subtree(copies.get(id(t), t))}
            rest = [_edge(n, r.channel.removesuffix("_box"), r.component, r.captured, self.own(self.made(n)), r.frame)
                    for n in its if isinstance(n, N.DRAWS) and id(n) not in inside and id(n) not in self._of]
            shown = copies.get(id(s.stage), s.stage).read("choice", captured=r.captured)
            plain = r.node.read_box(r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame) if out is None else out
            out = X.where(X.eq(shown, 1.0), reduce(pick, rest, side), plain)
        return out

    @staticmethod
    def _ends_as_nothing(pair: Pair) -> bool:
        """Whether nothing is seen of it once its change is over: it was a faded copy, or a point."""
        r = pair.shape.last(pair.index)
        return any((e.faded or e.point) and r == at for e, at in ((pair.source, 0.0), (pair.target, 1.0)))

    def _gone_with(self, pair: Pair) -> Pair:
        """The pair that stays where `pair` became nothing: the one it went the way of, else the first."""
        s = pair.shape
        if (its := self._staying.get(id(s))) is None:
            its = self._staying[id(s)] = {}
            for p in s.pairs:
                if not self._ends_as_nothing(p):
                    its.setdefault(None, p)
                    its.setdefault(id(p.target.handle), p)
        return its.get(id(pair.target.handle), its.get(None, s.pairs[0]))

    # -- which drawing -------------------------------------------------------------------------------
    def _choices(self) -> None:
        """Each node's `choice` through the film: a drawing from where its change begins; at the end of a replacement
        its own again, and nothing where it has become nothing, unless the next change has begun by then."""
        from .presence import _Event

        c = self.compiler
        order = {id(s): 2 * k for k, s in enumerate(self.all)}
        for its in self._of.values():
            node = its[0].node
            steps = []
            nothing = self._nothing(node)
            before = float(self.own(node)) if its[0].own else 0.0
            for pair, after in zip(its, [*its[1:], None]):
                s, iv, k = pair.shape, pair.shape.clock.interval, order[id(pair.shape)]
                steps.append((_Event(0.0, iv, "start", s.item, k), node, float(pair.choice)))
                if pair.turn:
                    end = float(pair.after)
                    if s.stays and end == nothing and s.instead is not None:
                        self._gone.setdefault(id(node), (nothing, []))[1].append((s, s.instead))
                elif s.stays:
                    gone = self._ends_as_nothing(pair)
                    end = nothing if gone else None
                    if gone and pair.own:
                        self._gone.setdefault(id(node), (nothing, []))[1].append((s, self._gone_with(pair).node))
                else:
                    end = before
                if s.stays:
                    before = float(pair.after if pair.turn else pair.choice)
                if end is not None and (after is None or self.over(s.item, after.shape.item)):
                    steps.append((_Event(0.0, iv, "end", s.item, k + 1), node, end))
            base = float(self.own(node)) if its[0].own else 0.0
            c.write_ranks(node, base, [(e, v) for g in c._in_time(steps) for e, _, v in g], prop="choice")
        for s in self.all:
            iv, k = s.clock.interval, order[id(s)]
            for node in s.hidden:
                for prop in _SEEN:
                    steps = [(_Event(0.0, iv, "start", s.item, k), node, 0.0)]
                    if not s.stays:
                        steps.append((_Event(0.0, iv, "end", s.item, k + 1), node, node.base(prop)))
                    c._write_said(node, prop, steps)


def _held_way(item) -> Tracker:
    """What holds how far the way of `item`, a change of shape, goes."""
    way = Tracker(type_name="Way")
    way.site, way.value = item.site, (0.0, 0.0)
    return way


def _comes_back(clip) -> bool:
    """Whether `clip` leaves its property as it found it, whatever that is."""
    if clip.kind == "tween":
        starts = clip.start if isinstance(clip.start, tuple) else (clip.start,)
        return all(isinstance(x, N.FromCurrent) for x in starts) and clip.rate is not None \
            and abs(X._evaluate(X.substitute((X.lift(clip.rate),), {0: 1.0})[0])) < NOWHERE
    if clip.kind != "progress":
        return False
    cur = tuple(0.31415926 + 0.17320508 * i for i in range(len(clip.expr)))  # none that a script would give
    try:
        end = [X._evaluate(x) for x in X.substitute(tuple(map(X.lift, clip.expr)), {0: 1.0, **{i + 1: v for i, v in enumerate(cur)}})]
    except (LookupError, TypeError, ValueError, AttributeError, ArithmeticError):  # it reads what no number stands for
        return False
    return all(abs(a - b) < NOWHERE for a, b in zip(end, cur))


def _said_by(clip):
    """`(progress, what it finds) -> what the clip makes of it`."""
    if clip.kind == "tween":
        first, end = (v if isinstance(v, tuple) else (v,) for v in (clip.start, clip.end))

        def alone(p, cur):
            r = p if clip.rate is None else X.substitute((X.lift(clip.rate),), {0: p})[0]
            begins = cur if isinstance(first[0], N.FromCurrent) else first
            return tuple((1.0 - r) * b + r * x for b, x in zip(begins, end, strict=True))
    else:
        def alone(p, cur):
            return X.substitute(tuple(map(X.lift, clip.expr)), {0: p, **{i + 1: b for i, b in enumerate(cur)}})
    return alone


def _outlined(node) -> bool:
    """Whether what `node` draws can be one of several outlines: a solid, a picture and a text written whole have one look."""
    return "choice" in node.property_names().values()


def _edge(n, which: str, i: int, captured: bool, k: int | None, frame=None):
    """A side of the box of drawing `k` of `n`; None: of the one its `choice` picks, without what is drawn under `n`."""
    if k is not None or not n.children:
        return n.read_box(which, i, captured=captured, frame=frame, drawing=k)
    shows, out = n.read("choice", captured=captured), _FAR if i < 3 else -_FAR  # a digit's slot
    for k in range(isinstance(n, N.PathSwitch), len(n.alternates) + 1):
        out = X.where(X.eq(shows, float(k)), n.read_box(which, i, captured=captured, frame=frame, drawing=k), out)
    return out


def _subtree(node) -> list:
    out, stack = [], [node]
    while stack:
        out.append(n := stack.pop())
        stack.extend(n.children)
    return out


def _ratio(opacity: dict, host: dict):
    """What an end is drawn with, by the opacity of its node and owners, over what the node that draws it has: 1.0
    where the two are drawn alike."""
    mine = [v for k, v in opacity.items() if k not in host]
    over = [v for k, v in host.items() if k not in opacity]
    if not mine and not over:
        return 1.0
    up, down = (reduce(lambda a, b: a * b, vs, 1.0) for vs in (mine, over))
    if not isinstance(down, Expr):
        return 0.0 if down == 0 else up / down
    return X.where(down > 0.0, up / X.where(down > 0.0, down, 1.0), 0.0)


def _said(item) -> str:
    from palladion.mobject.animate import AnimationBuilder

    path, line = item.site[:2]
    return f"{'`.animate`' if isinstance(item, AnimationBuilder) else type(item).__name__} at {path}:{line}"


def _item_of(x):
    """The animation that makes the change `x`: of one outline, of an object, of what an object is made of, or the animation itself."""
    x = x.shape if isinstance(x, Pair) else x.by if isinstance(x, Made) else x
    return x.item if isinstance(x, Shape) else x


def _name(node) -> str:
    return node.key or node.type_name


__all__ = ["Pair", "Shape", "Shapes", "leaf_of", "settled", "shares"]
