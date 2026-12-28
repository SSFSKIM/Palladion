"""One object that goes over into another as one shape, inside one compile (`Transform(a, b, as_one=True)`; `palladion.morph.as_one`
bends the drawings).

The object that is on the screen afterwards draws it: `a` for a `Transform`, `b` for a `ReplacementTransform`. The first of its
nodes holds, beside what it drew, **the stage** (`as_one.stage.stage`), and under a `Transform` **what it lands as**, a copy of
`b`'s nodes. Which of the three is seen goes by the `choice` of their leaves, so that the box of the object is that of what is seen:
its own leaves until the change begins, the stage while it runs, the copy from its end on, or its own again. A `Turn` says so of
each leaf, among the pairs of the changes that go part by part, so that one can follow the other.

What the object does meanwhile it does itself: the stage moves, turns and fades with the node that holds it, and its paints read
those of the leaves they are copies of, which go on being painted while they are not seen.

**In numbers.** The two drawings are bent before the film runs, so the shapes, the turns and the sizes of both are to be known where the
change begins; where they stand need not be. What isn't is refused by name (`CantLay`)."""

from __future__ import annotations

import math
import weakref
from dataclasses import dataclass, field
from functools import reduce
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core import Group, Shader, Tracker
from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import effects
from palladion.morph.family import End
from palladion.paint import node as gradients

from .animation import Change
from .shapes import PAINT, Pair, Shape, _above, _Drawn, _held_way, _ratio, _said, _subtree, settled, shares

#: What of the node that holds the stage works on that by itself.
_LIVE = {"opacity": (1.0,), "layer_opacity": (1.0,), "brightness": (1.0,), "stroke_scale": (1.0,)}
_FADE = "Fade from the one to the other, `P.FadeTransform(a, b)`"


@dataclass(eq=False)
class Turn(Pair):
    """A leaf that shows its drawing `choice` while the change runs, `after` when it is over, and `before` until any begins."""

    after: int = 0
    before: int | None = None
    painted: set = field(default_factory=set)  # (id(an animation), what of it) that it has already
    turn = True

    def paint(self, item, again, leaf, prop: str, node, whole: bool) -> None:
        """What `item` writes on `leaf`, or on `node` of its gradient, on this one of the whole too: once, whichever leaf that is of; a colour on
        every stop of a gradient; and with `whole` an opacity on what has one."""
        color = prop.endswith("_color")
        if node is leaf:
            part = prop.split("_")[0] if color else None
        elif color and isinstance(node, N.GradientStop):
            part = next((p for p in gradients.PARTS if (use := getattr(leaf, f"{p}_paint", None)) is not None and node in _subtree(use.node)), None)
        else:
            return
        what = f"{part}_color" if part else prop
        if (id(item), what) in self.painted:
            return
        self.painted.add((id(item), what))
        on = self.node
        if whole and what in ("fill_opacity", "stroke_opacity") and on.base(what) == 0:
            return
        if part and isinstance(use := getattr(getattr(on, f"{part}_paint", None), "node", None), N._Gradient):
            for stop in use.stop_list().children:
                again(stop, "fill_color")
        elif hasattr(type(on), what):
            again(on, what)


class WeakPairWarning(UserWarning):
    """Two drawings that go over as one shape are weak as a pair, and where."""


_SAID: weakref.WeakSet = weakref.WeakSet()  # the animations that have said so


def nothing(node) -> float:
    """The `choice` by which a node draws nothing."""
    return -1.0 if isinstance(node, N.Glyph) and N.own_drawing(node) != 1 else 0.0


def _draws(tops) -> list:
    return [n for top in tops for n in _subtree(top) if isinstance(n, N.DRAWS) and not any(a.group_part == fb.Part.Source for a in _above(n))]


@dataclass(eq=False)
class One(Shape):
    """One such change. `handle`: the object that draws it; `tops`: the outermost nodes of the two; `room`: what holds the stage
    and what it lands as, in the scene's directions; `copies`: `id(a node of the target) -> its copy`."""

    one = True
    handle: object = None
    tops: tuple = ()
    room: Group | None = None
    landed: Group | None = None
    copies: dict = field(default_factory=dict)
    wraps: list = field(default_factory=list)
    reads: list = field(default_factory=list)  # what the stage reads that may be nowhere on the screen
    instead: object = None  # what stands for a leaf of its own that draws nothing any more
    turns: list = field(default_factory=list)
    leaves: tuple = ()
    seen: list = field(default_factory=list)  # `id(a leaf of either) -> the drawing it shows` as the change begins
    built: bool = False
    stage: object = None  # a leaf of the stage
    made: object = None  # the stage
    amid: object = None  # the change before this one, on whose way it begins

    # -- what the others ask (`Shape`) ---------------------------------------------------------------
    def at(self, p, index: int = 0):
        return settled(self.by._progress(p, 0, 1, None))

    @property
    def staggered(self) -> bool:
        return False

    def goes(self, node) -> set:
        return {0, 1} if node in self.nodes else set()

    @property
    def lands(self) -> bool:
        """Whether the object is the other one when it is over."""
        return self.stays and self.last(0) == 1.0

    def taken(self, k: int) -> list:
        return self.leaves[k]

    def edge(self, r, copies: dict, pick):
        """A side of the object's box on its way, from that of the one drawing to that of the other, for a read `r` of the box of what holds it."""
        sides = []
        for k in (0, 1):
            own = k == (0 if self.drawer == "source" else 1)
            its = []
            for n in self.leaves[k]:
                if (seen := self.seen[k].get(id(n))) is not None:
                    n = n if own else self.copies.get(id(n), n)
                    its.append(copies.get(id(n), n).read_box(r.channel.removesuffix("_box"), r.component, captured=r.captured, frame=r.frame, drawing=seen))
            if not its:
                return None
            sides.append(reduce(pick, its))
        went = self.at(self.progress.read("value", 0, captured=r.captured))
        if self.drawer == "target" and r.component % 3 < 2:  # the source stays where it is
            if r.frame is not None:
                return None
            u, v, *_ = shares(went, self.by._path_arc())
            x, y = self.apart
            u, v = 1.0 - u, -v
            sides[0] = sides[0] + (u * x - v * y if r.component % 3 == 0 else u * y + v * x)
        return (1.0 - went) * sides[0] + went * sides[1]

    def refuse_part(self, item) -> DiagnosticError:
        return DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"{_said(item)} acts on a part of {self.handle!r} that {_said(self.item)} took over as one shape: it has the parts of "
            f"{self.by.target_mobject!r} from then on. Act on the whole, or write `ReplacementTransform(x, y, as_one=True)` there "
            "and act on the parts of y", *item.site[:2])

    # -- planning --------------------------------------------------------------------------------------
    def plan(self) -> None:
        S, c, item = self.shapes, self.shapes.compiler, self.item
        for k, h in enumerate((self.by.mobject, self.by.target_mobject)):
            if h.node is None and not h.submobjects:
                raise self._refusal(k, f"it draws nothing. {_FADE}")
        self.tops = tuple(tuple(m.node for m in c.lens.at(item, h).tree._carriers()) for h in (self.by.mobject, self.by.target_mobject))
        self.leaves = tuple(_draws(t) for t in self.tops)
        mine = 0 if self.drawer == "source" else 1
        for h in (self.by.mobject, self.by.target_mobject):
            self._refuse_part_of_one(h)
        for n in {id(n): n for n in (*self.leaves[0], *self.leaves[1])}.values():
            self._refuse_amid(n)
        self.amid = self._before()
        host = self.tops[mine][0]
        c._enroll(host)
        self.room = Group(type_name="AsOne")
        self.room.site, self.room._of_a_play = item.site, True
        host.add(self.room)
        self.nodes = self.tops[mine]
        self.seen = [{id(n): k for n in its if (k := S.drawing(n, item)) is not None and k != nothing(n)} for its in self.leaves]
        for n in self.nodes:
            S._movers.setdefault(id(n), []).append(self)
        for n in self.leaves[mine]:
            its = S._of.get(id(n), ())
            new = bool(its) and its[0].turn and not its[0].own  # it came with a change, and is no leaf the object was made with
            on_way = self.amid is not None and self.drawer == "source"
            if (seen := S.drawing(n, item)) != nothing(n) or on_way:
                self._turn(n, nothing(n), nothing(n) if self.lands or on_way else S.own(n) if seen is None else seen, own=not new)
        self._uncut(host)
        if self.lands:
            self._land()
        self._by_choice()
        S._at_once(self)
        S._casting(self)
        S.all.append(self)

    def _uncut(self, host) -> None:
        """What cuts all that is in the host, the edge of a page, is there only while the host's own drawing shows: once that draws nothing it would cut off all that is under way."""
        turned = {id(t.node) for t in self.turns}
        for n in host.children:
            if n.group_part not in (fb.Part.Clip, fb.Part.Mask) or vars(n).get("_shown_by") is not None:
                continue
            leaf = next((x for x in _subtree(n) if id(x) in turned), None)
            if leaf is not None:
                n._shown_by = leaf
                n.visible = n.base("visible") * X.where(X.eq(leaf.read("choice"), nothing(leaf)), 0.0, 1.0)

    def _before(self) -> One | None:
        """The change that the source is on its way in, or stays in, as this one begins."""
        S, its = self.shapes, None
        for s in S.all:
            if s.one and s.handle is self.by.mobject and S.began(s.item, self.item) and (its is None or S.began(its.item, s.item)):
                its = s
        if its is None or S.over(its.item, self.item) and (not its.stays or its.last(0) in (0.0, 1.0) and its.amid is None or its.lands):
            return None
        return its

    def _refuse_part_of_one(self, h) -> None:
        """Refuses `h`, an end of this, where it is a part of what an earlier change took over as one shape."""
        S, its = self.shapes, {id(x) for x in h.get_family()}
        for s in S.all:
            if s.one and s.stays and id(s.handle) not in its and S.began(s.item, self.item) and any(id(x) in its for x in s.handle.get_family()):
                raise s.refuse_part(self.item)

    def _refuse_amid(self, leaf) -> None:
        """What is on its way part by part has no outline before the build."""
        S = self.shapes
        for p in S._of.get(id(leaf), ()):
            if not p.turn and S.began(p.shape.item, self.item) and not S.over(p.shape.item, self.item):
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{_said(self.item)} takes over as one shape what {_said(p.shape.item)} still changes, part by part. Give the first one "
                    "as_one=True too, or start this one when that is over", *self.item.site[:2])

    def _turn(self, node, choice: float, after: float, own: bool = False, of=None) -> Turn:
        end = End(of)
        if isinstance(node, N._Path2D):
            node.switched = True
        t = Turn(end, end, node, int(choice), None, 0, own, self._goes_with, self, after=int(after), before=self.shapes.own(node) if own else int(nothing(node)))
        self.shapes._place(t)
        self.turns.append(t)
        return t

    @property
    def _goes_with(self) -> tuple:
        """What an animation of the whole writes on, that a leaf which came with the change has too."""
        its = self.leaves[0] if self.stays else ()
        return (its[-1], its[-1]) if its else ()

    def _land(self) -> None:
        """A copy of the target's nodes under the object's, for when the change is over."""
        from palladion.mobject.collection import VGroup, projection

        S, handles = self.shapes, {id(h.node): h for h in self.by.target_mobject.get_family() if h.node is not None}
        self.landed = Group(type_name="Landed")
        shown = []
        for top in self.tops[1]:
            copy = top.copy()
            for a, b in zip(_subtree(top), _subtree(copy), strict=True):
                self.copies[id(a)] = b
                if isinstance(a, N.ImagePaint) and a.footage is not None and b.footage is not a.footage:
                    # The landing is present under the host even before the change; its movie is not.
                    b.footage._movie_origin = id(a.footage), self.clock.interval
                if isinstance(a, N.DRAWS):
                    if (seen := S.drawing(a, self.item)) == nothing(a):
                        b.choice = nothing(a)
                        continue
                    after = S.own(a) if seen is None else seen
                    turn = self._turn(b, nothing(a), 1.0 if after is None else float(after), of=handles.get(id(a)))
                    for leaf in {id(n): n for n in self.leaves[0]}.values():
                        S._parts.setdefault(id(leaf), []).append(turn)
                    drawn = _Drawn(b)
                    drawn._shows = handles.get(id(a))
                    shown.append(drawn)
            outer, inner = Group(type_name="Placed"), Group(type_name="Placed")
            self.landed.add(outer)
            outer.add(inner)
            inner.add(copy)
            self.wraps.append((outer, inner))
        from .as_one_picture import light_on_copies

        light_on_copies(self.copies, (n for t in self.tops[1] for n in _subtree(t)))
        self.room.add(self.landed)
        if not shown:
            raise self._refusal(1, f"it draws nothing. {_FADE}")
        self.instead = shown[0].node
        landed = projection(VGroup(), shown)
        S.makeup.take_over(self.handle, self, (landed,), S._members(self.item, self.handle)[1], S.compiler.lens.changes(self.item, self.handle))

    # -- in numbers --------------------------------------------------------------------------------------
    def number(self, node, prop: str) -> tuple:
        """What a property is as the change begins."""
        if prop == "visible" and (leaf := vars(node).get("_shown_by")) is not None:  # what cuts a page (`_uncut`)
            return (0.0 if self.shapes.drawing(leaf, self.item) == nothing(leaf) else 1.0,)
        got = self._numbers.get((id(node), prop), ())
        if not got:
            if (id(node), prop) in self._numbers:
                return ()  # it follows itself
            self._numbers[id(node), prop] = ()
            S = self.shapes
            got = S._held(node, prop, self.item, S._starting(node, (prop,), self.item)) or self._amid(node, prop, S._first(self.item)) \
                or self._follows(node, prop)
            if got is None:
                from palladion.morph.as_one.drawn import CantLay

                raise CantLay(f"the {prop} of its {node.type_name} is not known where the change begins, for it follows a value or something else "
                              "moves it then", "Start the change when that is over, or give it a copy that stands")
            self._numbers[id(node), prop] = got
        return got

    def _follows(self, node, prop: str) -> tuple | None:
        """The same of what follows other properties, whose numbers are known."""
        if node.clips(prop):
            return None
        base = node.base(prop)
        return self._values(base if isinstance(base, tuple) else (base,), node if isinstance(node, N.WholePicture) and node.casts else None)

    def _values(self, exprs, cast=None) -> tuple | None:
        """Numbers for what is computed from properties whose numbers are known."""
        def leaf(e):
            r = e.owner
            if e.op != X.Op.Read or r.captured:
                return None
            # A shadow's angle and length keep the offset in the room's axes (effects.tie).
            if cast is not None and r.channel == "world" and r.node is cast.parent and r.frame is None and r.component in (0, 1, 4, 5):
                return self._around(cast)[(0, 1, 4, 5).index(r.component)]
            if r.channel != "property":
                return None
            its = self.number(r.node, r.node.property_names()[r.property])
            return its[r.component] if its else None

        try:
            values = X.replace_leaves(tuple(map(X.lift, exprs)), leaf)
            return tuple(float(X._evaluate(X.lift(v))) for v in values)
        except (LookupError, TypeError, ValueError, AttributeError, ArithmeticError):
            return None

    def _amid(self, node, prop: str, frame) -> tuple | None:
        """The same on a frame while other animations change it."""
        c = self.shapes.compiler
        base = node.base(prop)
        base = base if isinstance(base, tuple) else (base,)
        if frame is None or any(isinstance(x, Expr) for x in base):
            return None
        value, its = tuple(map(float, base)), []
        for clip in node.clips(prop):
            if (span := c._interval_frames(clip.interval, c._solved)) is None or clip.additive or clip.release or clip.kind not in ("tween", "progress"):
                return None
            its.append((*span, clip))
        for a, b, clip in sorted(its, key=lambda x: x[:2]):
            if a > frame or a == frame and b > a:
                continue
            p = 1.0 if frame >= b else (frame - a) / (b - a)
            try:
                if clip.kind == "tween":
                    r = p if clip.rate is None else float(X._evaluate(X.substitute((X.lift(clip.rate),), {0: p})[0]))
                    starts, ends = (x if isinstance(x, tuple) else (x,) * len(value) for x in (clip.start, clip.end))
                    starts = [v if isinstance(s, N.FromCurrent) else float(X._evaluate(X.lift(s))) for s, v in zip(starts, value)]
                    value = tuple((1 - r) * s + r * float(X._evaluate(X.lift(e))) for s, e in zip(starts, ends, strict=True))
                else:
                    value = tuple(float(X._evaluate(x)) for x in X.substitute(tuple(map(X.lift, clip.expr)), {0: p, **{i + 1: v for i, v in enumerate(value)}}))
            except (LookupError, TypeError, ValueError, AttributeError, ArithmeticError):  # it reads what no number stands for
                return None
        return value

    def _line(self, node):
        """What outline a leaf draws as the change begins; None: none."""
        from palladion.morph.as_one.drawn import CantLay, Line, line_of, points_of

        S = self.shapes
        seen, own = S.drawing(node, self.item), S.own(node)
        if seen is not None and seen == nothing(node):
            return None
        if node.type_name == "Unpaired" or seen != own and seen is not None:
            raise CantLay("an earlier change of shape, part by part, left it with an outline that only the build has",
                          "Give that one as_one=True too, or write it `ReplacementTransform(x, y)` and go on from y")
        if hasattr(type(node), "trim_start") and (self.number(node, "trim_start")[0], self.number(node, "trim_end")[0]) != (0.0, 1.0):
            raise CantLay(f"its {node.type_name} is drawn in part only", "Start the change when it is drawn whole")
        if isinstance(node, N.Glyph):
            from palladion.morph.as_one.picture import glyph

            return glyph(node, self._letters, self.number)
        for part in ("fill", "stroke"):
            use = getattr(node, f"{part}_paint", None)
            if use is not None and isinstance(use.node, Shader):
                raise CantLay(f"its {node.type_name} is painted by a shader, which cannot be drawn inside a picture", _FADE)
        if self.amid is not None and any(n is self.amid.made for n in _above(node)):
            if (like := vars(node).get("_like")) is not None:  # a picture of a part, on a net that reaches beyond it
                return Line(like[0], points_of(like[1], self._values))
            return Line(node.verbs, points_of(node.terms, self._values), node.widths)
        return line_of(node)

    def _later(self, node, prop: str) -> bool:
        """Whether something changes a property once this has begun."""
        c, begins = self.shapes.compiler, self.shapes._first(self.item)
        for clip in node.clips(prop):
            span = c._interval_frames(clip.interval, c._solved) if begins is not None else None
            if span is None or span[1] > begins:
                return True
        return False

    def _live(self, node, prop: str) -> tuple | None:
        node = self.copies.get(id(node), node)
        if self.amid is not None and any(n is self.amid.made for n in _above(node)):
            return self._amid_live(node, prop)
        if not self._later(node, prop):
            return None
        self.reads.append(node)
        return tuple(node.read(prop, k) for k in range(getattr(type(node), prop).components))

    def _amid_live(self, node, prop: str) -> tuple | None:
        """What of the stage of the change before goes on: what reads its progress stands where that was."""
        its, begins = node.base(prop), self.amid.progress
        its = its if isinstance(its, tuple) else (its,)
        if not any(isinstance(x, Expr) for x in its):
            return None

        def leaf(e):
            r = e.owner
            if e.op != X.Op.Read or r.channel != "property" or r.captured:
                return None
            if r.node is begins or not self._later(r.node, name := r.node.property_names()[r.property]):
                return self.number(r.node, r.node.property_names()[r.property])[r.component]
            self.reads.append(r.node)
            return None if name else None

        out = tuple(X.replace_leaves(tuple(map(X.lift, its)), leaf))
        return out if any(isinstance(x, Expr) and x.has_time for x in out) else None

    # -- where the two stand --------------------------------------------------------------------------------
    def _around(self, node) -> tuple:
        """How what holds a node turns and sizes it: a map without a place."""
        from palladion.morph.as_one.drawn import STILL, placed
        from palladion.rig.reads import is_scene

        m, n = STILL, node.parent
        while n is not None and not is_scene(n):
            m = gradients._through(placed(n, lambda n, prop: (0.0, 0.0, 0.0) if prop == "translation" else self.number(n, prop)), m)
            n = n.parent
        return m

    def _strokes(self, node) -> float:
        """By how much what holds a node widens its strokes."""
        return math.prod((float(self.number(n, "stroke_scale")[0]) for n in _above(node.parent) if n is not None and n.parent is not None), start=1.0)

    def _origin(self, node) -> tuple:
        """Where a node's own origin stands in the scene, in numbers or as the change finds it."""
        from palladion.morph.as_one.drawn import placed, through
        from palladion.rig.reads import is_scene

        p, n = None, node
        S = self.shapes
        while n is not None and not is_scene(n):
            beside = S._beginning(n, self.item)
            t = S._held(n, "translation", self.item, beside)
            if t is None or "translation" in S.compiler.followed(n, self.item):
                return tuple(node.read_world(12 + k, captured=True) for k in (0, 1))
            p = np.array(t[:2]) if p is None else through(placed(n, lambda n, prop, t=t: t if prop == "translation" else self.number(n, prop)), p)[0]
            n = n.parent
        return (0.0, 0.0) if p is None else tuple(map(float, p))

    def _side(self, k: int):
        """One of the two as a drawing, in the scene's directions and sizes, told from where the origin of its first node stands."""
        from palladion.morph.as_one.drawn import CantLay, Drawn

        tops, holds = self.tops[k], k == (0 if self.drawer == "source" else 1)
        amid = self.amid if k == 0 else None
        if amid is not None:
            tops = (amid.made,)
        from .as_one_picture import needs_picture, pictures, refuse_cast_outside

        sheet = needs_picture(tops, self.room)
        if not sheet:
            self._refuse_casts(k)
        host = self.tops[0 if self.drawer == "source" else 1][0]
        arounds, rel = [self._around(t) for t in tops], [(0.0, 0.0)]
        for t in tops[1:]:
            if t.parent is not tops[0].parent:
                raise CantLay("its parts lie in different groups", "Give both ends as one group")
            d = np.array(self.number(t, "translation")[:2]) - self.number(tops[0], "translation")[:2]
            rel.append(tuple(d @ np.reshape(arounds[0][:4], (2, 2))))
        shown = {}
        for t in tops:
            share = 1.0 if holds else _ratio(self.shapes._shown(t.parent, self.item), self.shapes._shown(host, self.item))
            if isinstance(share, Expr):
                raise CantLay("it fades as the change begins", "Start the change when that is over")
            shown[id(t)] = share

        def number(node, prop: str) -> tuple:
            if id(node) in shown:
                if prop == "translation" and amid is None:
                    return 0.0, 0.0, 0.0
                if holds and prop in _LIVE:
                    return _LIVE[prop]
                if prop == "opacity":
                    return (self.number(node, prop)[0] * shown[id(node)],)
            return self.number(node, prop)

        strokes = [self._strokes(t) * (float(self.number(t, "stroke_scale")[0]) if holds else 1.0) for t in tops]
        its = [(t, (*m[:4], *at), w) for t, m, at, w in zip(tops, arounds, rel, strokes, strict=True)]
        drawn = Drawn(its, number, self._line, self._live, self._values).seen()

        def make_picture():
            refuse_cast_outside(self, tops)
            return pictures(self, [its], number)[0]

        def of_pieces(some):
            it = drawn.tops[0]
            return pictures(self, [[(p.node, p.parent_map, p.within)] for p in some], number, None if amid is None else (it.map, it.thick))

        drawn.make_picture = make_picture
        if sheet:
            drawn.picture = make_picture()
            drawn.of_pieces, drawn.needs = of_pieces, lambda p: needs_picture((p.node,), self.room)
        drawn.after = self._painted(drawn, lambda to: Drawn(its, lambda node, prop: to.get((id(node), prop)) or number(node, prop), self._line))
        return SimpleNamespace(drawn=drawn, arounds=arounds, rel=rel, shown=shown, strokes=strokes)

    def _painted(self, drawn, again) -> tuple | None:
        """The drawing as something paints it while the change runs, and how far that has come; None: nothing does."""
        from palladion.morph.as_one.drawn import _all

        c, whole = self.shapes.compiler, self.clock.interval
        got = c._solved_pair(whole, whole)
        to, most = {}, (1e-6, None)
        for p in drawn.leaves if got is not None else ():
            uses = [n for part in ("fill", "stroke") if (use := getattr(p.node, f"{part}_paint", None)) is not None for n in _all(use.node)]
            for n, prop in ((n, prop) for n in (p.node, *uses) for prop in (*PAINT, "opacity") if hasattr(type(n), prop)):
                on = self.copies.get(id(n), n)
                if n is not p.node and prop == "stroke_color" or not self._later(on, prop) or (last := self._amid(on, prop, got[0][1])) is None:
                    continue
                first = self.number(n, prop)
                to[id(n), prop] = last
                k = max(range(len(last)), key=lambda k: abs(last[k] - first[k]))
                if abs(last[k] - first[k]) > most[0]:
                    most = abs(last[k] - first[k]), (on, prop, k, first[k], last[k])
        if most[1] is None:
            return None
        on, prop, k, a, b = most[1]
        self.reads.append(on)
        return again(to), X.clip((on.read(prop, k) - a) / (b - a), 0.0, 1.0)

    def _refuse_casts(self, k: int) -> None:
        from palladion.morph.as_one.drawn import CantLay

        whole = (self.by.mobject, self.by.target_mobject)[k]
        for h in whole.get_family():
            if h is not whole and h.node is not None and h.node not in self.tops[k] and effects.cast_by(h):
                raise CantLay(f"a part of it, {h!r}, casts a shadow or a glow of its own", "Give that to the whole object")

    def _refusal(self, k: int, said) -> DiagnosticError:
        h = (self.by.mobject, self.by.target_mobject)[k]
        return DiagnosticError("MANIM_FORM_UNSUPPORTED", f"{_said(self.item)} takes {self.by.mobject!r} over into {self.by.target_mobject!r} as one shape, "
                                                         f"which can't be done yet with {h!r}: {said}.", *self.item.site[:2])

    # -- writing ------------------------------------------------------------------------------------------
    def write(self) -> None:
        S, c = self.shapes, self.shapes.compiler
        self._refuse_parts()
        moved = len(S._moved)
        self.build()
        c.current = self.item
        S._way(self)
        S._stay_behind(moved)
        if self.by._repaints:
            S._cast(self)

    def _refuse_parts(self) -> None:
        """Refuses what acts on a part of the object while it is one shape, and, of a `Transform`, from then on."""
        S, c, item = self.shapes, self.shapes.compiler, self.item
        ends = self.stays
        for w in self._partly():
            if w is item or c._holds(w, item) or c._holds(item, w) or S.over(w, item) or not ends and S.over(item, w):
                continue
            if S.over(item, w):
                raise self.refuse_part(w)
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED",
                f"{_said(w)} acts on a part of {self.handle!r} while {_said(item)} takes it over as one shape, which has no parts on its way. Act on "
                "the whole meanwhile, or on the part before or after", *w.site[:2])

    def _partly(self) -> list:
        """The animations that write on some of the object's nodes, bring them on or take them off, and are not of the whole of it."""
        from palladion.animation.add import Add
        from palladion.animation.remove import Remove

        c, out = self.shapes.compiler, {}
        its = [n for t in self.nodes for n in _subtree(t) if n not in self.nodes or len(self.nodes) > 1]
        inside = {id(n) for n in _subtree(self.room)}
        for n in its:
            if id(n) in inside:
                continue
            for prop in n.property_names().values():
                for w in c.writers(n, prop):
                    out.setdefault(id(w), w)
        partly = [w for w in out.values() if getattr(w, "mobjects", ()) and all(m is not self.handle for h in w.mobjects for m in h.get_family())]
        return partly + [w for w in c.items if isinstance(w, (Add, Remove)) and id(w) not in out and self._takes_a_part(w)]

    def _takes_a_part(self, w) -> bool:
        """Whether some of what the object was drawn by, and not all of it, comes on or goes by `w`."""
        those = {id(m.node) for h in w.mobjects for m in h.get_family() if m.node is not None}
        met = [any(id(x) in those for x in _above(n)) for n in self.leaves[0 if self.drawer == "source" else 1]]
        return any(met) and not all(met)

    def build(self) -> None:
        """Lays the two on each other and draws what is under way."""
        from palladion.morph.as_one.drawn import CantLay

        if self.built:
            return
        self.built, self._numbers, self._letters = True, {}, {}
        c, k = self.shapes.compiler, 0
        if self.amid is not None:
            self.amid.build()
        c.current = self.item
        c.tween(self.progress, "value", start=(0.0, 0.0), to=(1.0, 0.0), during=self.clock)
        if self.amid is not None and self.drawer == "source":
            for n in _draws([self.amid.made]):
                self._turn(n, nothing(n), nothing(n))
        try:
            first = self._side(0)
            k = 1
            self._freeze()
            second = self._side(1)
            self._build(first, second)
        except CantLay as e:
            raise self._refusal(k if e.of is None else e.of, e) from None

    def _build(self, first, second) -> None:
        from palladion.morph.as_one.stage import between

        S = self.shapes
        curve = between(first.drawn, second.drawn, self._marks(first, second), self._same(first, second), [_names(h) for h in (self.by.mobject, self.by.target_mobject)])
        if curve.weak is not None:
            self._warn(*curve.weak)
        holds = 0 if self.drawer == "source" else 1
        self.middles = curve.middles
        host = self.tops[holds][0]
        self._straight(host)
        if not S._brief(self):
            made = curve.stage(self.at(self.moving), at=curve.middles[holds])
            self.into.add(made)
            self.made, r = made, self.last(0)
            for n in _draws([made]):
                n.site = self.item.site
                self._turn(n, 1.0, 0.0 if r == 1.0 or r == 0.0 and self.amid is None or not self.stays else 1.0)
                self.stage = n
        if self.lands:
            self._settle(second)
        self._by_choice()

    def _by_choice(self) -> None:
        """What is in the room is there or not by its leaves' `choice`, whatever puts the object on the screen or takes it off."""
        for n in _subtree(self.room):
            n._by_choice = True

    def _straight(self, host) -> None:
        """Gives the room for the stage the scene's own directions and sizes, whatever holds it."""
        from palladion.morph.as_one.drawn import placed

        here = gradients._through(self._around(host), placed(host, lambda n, prop: (0.0, 0.0, 0.0) if prop == "translation" else self.number(n, prop)))
        self.into = self.room
        if (w := self._strokes(host) * float(self.number(host, "stroke_scale")[0])) != 1.0:
            self.room.stroke_scale = 1.0 / w
        if inner := _lay_out(self.room, np.linalg.inv(np.reshape(here[:4], (2, 2)))):
            kids, self.room.children = list(self.room.children), []
            for n in kids:
                n.parent = None
            inner.add(*kids)
            self.room.add(inner)
            self.into = inner

    def _freeze(self) -> None:
        """Gives what the object lands as the numbers the target has as the change begins."""
        for top in self.tops[1] if self.lands else ():
            for a in _subtree(top):
                if isinstance(a, (N.Form, N.FormPaint, N.FormLight, N.FormLamp)):
                    continue  # a landing still reads its lamps
                for prop in a.property_names().values():
                    base = a.base(prop)
                    if prop != "choice" and (prop, a) != ("translation", top) and (a.clips(prop) or any(
                            isinstance(x, Expr) for x in (base if isinstance(base, tuple) else (base,)))):
                        v = self.number(a, prop)
                        setattr(self.copies[id(a)], prop, v if len(v) > 1 else v[0])

    def _settle(self, side) -> None:
        """Puts what the object lands as where the stage ends."""
        self.landed.translation = (*map(float, self.middles[0] - self.middles[1]), 0.0)
        for top, (outer, inner), m, at, w in zip(self.tops[1], self.wraps, side.arounds, side.rel, side.strokes, strict=True):
            outer.translation, outer.stroke_scale, outer.opacity = (*at, 0.0), w, side.shown[id(top)]
            _lay_out(outer, np.reshape(m[:4], (2, 2)), inner)
            self.copies[id(top)].translation = (0.0, 0.0, 0.0)

    def far(self, lay: bool) -> tuple:
        """`Shapes._apart`, of the middles the two drawings are told by."""
        if not lay:
            return (math.inf, math.inf), False
        ends = [tuple(o + float(m) for o, m in zip(self._origin(tops[0]), middle)) for tops, middle in zip(self.tops, self.middles)]
        known = [not any(isinstance(x, Expr) for x in e) for e in ends]
        if all(known):
            apart = tuple(b - a for a, b in zip(*ends))
            return (None if max(map(abs, apart)) < 1e-9 else apart), True
        S, held = self.shapes, self.went or _held_way(self.item)
        S.ways[id(held)] = held
        S.compiler.change(Change(held, "value", lambda p, cur: tuple(b - a for a, b in zip(*ends, strict=True))), S._instant(self))
        return tuple(held.read("value", i) for i in range(2)), known[1]

    # -- what an author knows of the two ----------------------------------------------------------------------
    def _marks(self, first, second) -> list:
        """What `same=` says, places of the two drawings."""
        from palladion.morph.as_one.drawn import CantLay

        out = []
        for one in self.by.same:
            pair = []
            for k, (what, side) in enumerate(zip(one, (first, second), strict=True)):
                if isinstance(what, tuple):
                    at = self._origin(self.tops[k][0])
                    if any(isinstance(x, Expr) for x in at):
                        raise CantLay(f"where it stands as the change begins is known only when the film is built, and same= gives the place {what}",
                                      "Name parts there, `same=[(a[\"hand\"], b[\"hand\"])]`, or start the change when nothing moves it")
                    pair.append(np.array(what) - at)
                    continue
                its = {id(n) for m in what._carriers() for n in _subtree(m.node)}
                its = [p.points for p in side.drawn.leaves if id(p.node) in its and len(p.points)]
                if not its:
                    raise CantLay(f"it does not draw {what!r}, which same= names, as the change begins", "Name a part that is seen then, or give its place, (x, y)")
                its = np.concatenate(its)
                pair.append((its.min(0) + its.max(0)) / 2)
            out.append(tuple(pair))
        return out

    def _same(self, first, second) -> list:
        """What `same=` names, as the nodes that draw it: a pair of sets of their ids."""
        out = []
        for one in self.by.same:
            if not any(isinstance(what, tuple) for what in one):
                out.append(tuple({id(n) for m in what._carriers() for n in _subtree(m.node)} for what in one))
        return out

    def _warn(self, why: str, at) -> None:
        """Says where the two are weak as a pair, once a line."""
        import warnings

        if self.by in _SAID:
            return
        _SAID.add(self.by)
        what = f"{_said(self.item)}: {self.by.mobject!r} and {self.by.target_mobject!r}"
        at = "" if at is None else f" (about ({at[0]:.1f}, {at[1]:.1f}) from their middles, halfway)"
        warnings.warn_explicit(f"{what} look like one thing drawn twice, but lie too far from each other to be followed{at}, so the one melts into the other. Say what is the "
                      "same in both, a head, a hand, a foot: `same=[((x, y), (x, y)), ...]`, places of the one and of the other, or the names of parts; or play it over a drawing between the two"
                      if why == "far" else
                      f"{what} are drawn differently inside their outlines{at}: what goes across there fades from its one place to the other. Play it over a drawing "
                      "between the two, or, where both have the same parts, leave out as_one=", WeakPairWarning, *self.item.site[:2])


def _names(h) -> dict:
    """What an author called the parts of a drawing, by the ids of their nodes. A word and a number (`path12`, `brown-3`) is a program's, and says nothing."""
    import re

    from palladion.mobject.names import element

    out: dict = {}
    for m in h.get_family():
        e = element(m)
        if e is not None and m.node is not None and (its := tuple(x for x in (e.id, e.label) if x and not re.fullmatch(r"[A-Za-z]*[-_ ]?\d[\d-]*", x))):
            out[id(m.node)] = its
    return out


def _lay_out(outer, m: np.ndarray, inner=None):
    """Gives a group the map `m`, whose rows say where x and y go; where that takes two, `inner` the first of them, or a new one, which is given back."""
    if np.allclose(m, np.eye(2), atol=1e-12):
        return None
    u, s, v = np.linalg.svd(m.T)
    if np.linalg.det(u) < 0:
        u, s = u * (1, -1), s * (1, -1)
    if np.linalg.det(v) < 0:
        v, s = v * [[1], [-1]], s * (1, -1)
    turn = lambda q: math.atan2(q[1, 0], q[0, 0])  # noqa: E731
    if abs(abs(s[0]) - abs(s[1])) < 1e-12 * abs(s[0]):  # as large each way
        outer.angle, outer.scale = turn(u @ v if s[1] > 0 else u @ np.diag((1, -1)) @ v @ np.diag((1, -1))), (float(s[0]), float(s[1]), 1.0)
        return None
    inner = inner or Group(type_name="Placed")
    outer.angle, outer.scale, inner.angle = turn(u), (float(s[0]), float(s[1]), 1.0), turn(v)
    return inner


__all__ = ["One", "Turn", "WeakPairWarning"]
