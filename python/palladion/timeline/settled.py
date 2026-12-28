"""Held end of a proved edit, before timing is solved.

Lower the same views as the clip writer. Evaluate all persistent channels
against one start, then publish them together. A capture with no number
here is *unknown*, never a live expression in a snapshot. A map changes the
binding itself; a released channel leaves it alone.
"""

from __future__ import annotations

import contextlib
import copy
import math
from collections import Counter
from dataclasses import replace
from functools import partial
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.expr import reads_in
from palladion.mobject import plain_reads
from palladion.mobject.animate import AnimationBuilder, _StyleRead
from palladion.mobject.cuts import counted
from palladion.mobject.effects import restate
from palladion.mobject.handle import settling
from palladion.core.properties import LINEAR, UNPLACED
from palladion.mobject.form import DEEP, TILTED, by_hand, stands
from palladion.mobject.frame import Frame, add, affine_vector, inverse, leans, linear_of, matmul3, mul, numbers
from palladion.mobject.lowering import _chain, _owner_attr, hand_of
from palladion.mobject.membership import HELD, owner_of, reachable, scene_affine, scene_linear
from palladion.mobject.style import undrawn_field
from palladion.mobject.turn_to import place_of
from palladion.mobject.typeset import Typeset

from .animation import TRANSFORM, Parallel
from .mapped import Given, Move, _Sum, left_to, maps, moves_what_swings

_UNKNOWN = plain_reads._NotNumbers
_HELD = ("moves a live value that another animation of its play holds (suspend_mobject_updating=True), and "
         "nothing here says whether the two play at once: the move lasts only where they do not")


def _components(value):
    return value if isinstance(value, tuple) else (value,)


def _world(h, component):
    """The same owner map as a placed read or a detached copy. Slot
    origins aren't node properties; a linear read doesn't need them."""
    col, row = divmod(component, 4)
    if row == 3:
        return float(col == 3)
    if col < 3:
        M, A = linear_of(h.node), scene_linear(h)
        return (M if A is None else matmul3(A, M))[row, col]
    if isinstance(h, Typeset):
        h._typeset_frame()  # a text stands about its ink's middle from the first read of where it stands
    t = place_of(h)
    above = scene_affine(h)
    if above is None:
        return t[row]
    A, b = above
    value = b[row]
    for k in range(3):
        value = add(value, mul(A[row, k], t[k]))
    return value


def _owners_above(h) -> list:
    out = []
    while (h := owner_of(h)) is not None:
        out.append(h)
    return out


def _own(h, t):
    node = h.node
    if t.channel == "world":
        col, row = divmod(t.component, 4)
        return linear_of(node)[row, col]
    with _edited(*((node, p, v) for p, v in UNPLACED.items() if p != "skew" or leans(node.base(p)))):
        return plain_reads._box_component(h, t.channel, t.component)


@contextlib.contextmanager
def _edited(*values):
    """The shadows with other `values`, `(node, property, value)` each, as plays would leave them: what lays them out
    measures what it did."""
    from palladion.layout.measure import keep_laid_out, laid_out, lay_out_as

    held = [(node, prop, node.base(prop), laid_out(node)) for node, prop, _ in values]
    try:
        for node, prop, value in values:
            if prop in TRANSFORM:
                keep_laid_out(node, prop)
            _put(node, prop, value)
        yield
    finally:
        for node, prop, value, measured in reversed(held):
            _put(node, prop, value)
            lay_out_as(node, measured)


class Together:
    """Edits of one object that overlap, each taken where it starts and all made one by the compile's own rules: moves as
    `moves.Together` has them, any other property as `takeover` has it. `spans`: the frames each runs over, `(first, last)`.
    `cuts` are what each leaves, in the order they start; None where that is not known at the script's line."""

    def __init__(self, state, leaves, spans, writing):
        self.state, self.base, self.known = state, {}, {}
        self.edits, self.runs, self.of = [], {}, {}  # the moves; (id(handle), property) -> what the edits make of it in turn
        self.rewritten = set()  # the ids of the nodes that stand otherwise than each edit by itself found
        self.found = SimpleNamespace(start=self._start, capture=self._capture, place=self._place, box=self._box)
        self.cuts = None
        try:
            for i in sorted(range(len(leaves)), key=lambda i: spans[i][0]):
                with self._at(spans[i][0]) if leaves[i].looks else contextlib.nullcontext():
                    if (cut := state._prepared(leaves[i], writing)) is None or any(c.stops is not None for c, _ in cut.changes):
                        return
                    self._take(cut, i, spans[i])
            self._made_one([*self.of.values()])
            self.cuts = [*self.of.values()]
        except Exception:  # noqa: BLE001 - what one finds as it starts is not known here
            return

    def _take(self, cut, index, span) -> None:
        """What `cut` does, from now on among what the later ones find."""
        from . import moves, takeover

        def at(c, p, *cur):
            return tuple(c.finish(cur) if c.finish is not None and not isinstance(p, X.Expr) and p == 1. else c.value(p, cur))

        def takes(edit, cut):
            edit.forget()
            for c, alone in cut.changes:
                if not c.silent:
                    edit.takes(c.node, c.prop, partial(at, c), adds=c.adds, alone=alone)
                    self._keep(cut.handles[id(c.node)], c.prop)

        edit = moves.Edit(cut.item, None, *span, index=index, by=(cut.item,))
        self.edits.append(edit)
        self.of[id(edit)] = cut
        if self._at_length():
            for e in self.edits:
                takes(e, self.of[id(e)])
            self.known = {}
        else:
            takes(edit, cut)
        for h, c in cut.paints:
            self._keep(h, c.prop)
            part, key = takeover._Part(cut.item, cut.in_numbers(c), None, None, False, span, index), (id(h), c.prop)
            if key in self.runs:
                self.runs[key].take(part)
                continue
            node, was = self.base[key]
            with self._at(0):
                self.runs[key] = takeover._Run(None, node, c.prop, [part])
            if was is None:
                self.runs[key].numbers[0] = None
        self.known = {frame: v for frame, v in self.known.items() if frame <= span[0]}

    def _at_length(self) -> bool:
        """Has a form be written at length whose node, or what that is drawn inside, another of them turns or sizes meanwhile,
        and out of the picture's plane where that one may take it there. Returns whether any came to be so."""
        cuts = [*self.of.values()]
        forms = [{id(c.form): c.form for c, _ in cut.changes if c.form is not None}.values() for cut in cuts]
        any_did, more = False, True
        while more:
            more = False
            linear, rotated, deep = ([{id(c.node) for c, _ in cut.changes if c.prop in LINEAR and not c.silent and does(c)}
                                      for cut in cuts] for does in (
                lambda c: True, lambda c: c.prop == "rotation",
                lambda c: c.prop == "rotation" and not c.level or c.prop == "skew" and not (c.form and c.form.flat)))
            for i, form in ((i, form) for i, of in enumerate(forms) for form in of):
                its, above = id(form.node), {id(n) for n in _chain(form.node)}
                turned, spun, tilted = (set().union(*(x for j, x in enumerate(of) if j != i)) for of in (linear, rotated, deep))
                if not form.general and (its in turned or above & turned):
                    form.general = more = True
                    self.rewritten.add(its)
                if form.general and form.flat and (its in spun | tilted or not form.card and above & tilted):
                    form.flat, more = False, True
                    self.rewritten.add(its)
            any_did |= more
        return any_did

    def _keep(self, h, prop) -> None:
        """Notes what `prop` is before all of them."""
        if (id(h), prop) not in self.base:
            pose = self.state.touch(h)
            if prop == "translation" and isinstance(pose, Typeset):
                pose._typeset_frame()
            mark = self.state.unknown.get(id(h))
            self.base[id(h), prop] = pose.node, None if mark and prop in mark.fields else _components(pose.node.base(prop))

    # -- the object at a frame
    def _values(self, frame) -> dict:
        """What the edits that start before `frame` make of all that they change, as it begins: `{(id(handle), property):
        value}`. Raises where a number is not known."""
        if frame not in self.known:
            out, sofar = {}, [e for e in self.edits if e.first < frame]
            for h, nid in {id(self.of[id(e)].handles[n]): n for e in sofar for n in e.nodes}.items():
                mine = [e for e in sofar if nid in e.nodes]
                if any(n == nid for e in mine for n, _ in e.alone):
                    raise _UNKNOWN  # it moves by what it follows
                for prop, value in self._pose(mine, nid, frame).items():
                    out[h, prop] = tuple(map(self.of[id(mine[0])]._number, value))
            out.update((key, run.number(frame)) for key, run in self.runs.items() if run.reigns[0].a < frame)
            self.known[frame] = out
        if any(value is None or None in value for value in self.known[frame].values()):
            raise _UNKNOWN
        return self.known[frame]

    def _pose(self, edits, nid, frame) -> dict:
        from . import moves

        return moves.Together(edits[0].nodes[nid], edits, self.found).pose(when=moves.When(True, frame))

    @contextlib.contextmanager
    def _at(self, frame):
        """The shadows as the object is when `frame` begins."""
        values = self._values(frame) if frame > 0 else {}
        with _edited(*((self.base[key][0], key[1], value) for key, value in values.items())):
            yield

    # -- what the moves ask (`moves.Together`)
    def _start(self, node, prop):
        cut = next(cut for cut in self.of.values() if id(node) in cut.handles)
        h = cut.handles[id(node)]
        self._keep(h, prop)
        if (was := self.base[id(h), prop][1]) is None:
            raise _UNKNOWN
        return was

    def _capture(self, edit, e):
        with self._at(edit.first):
            got = self.of[id(edit)]._capture(e)
        return e if got is None else got

    def _place(self, edit, node):
        with self._at(edit.first):
            pose = self.state.state(self.of[id(edit)].handles[id(node)])
            with _edited((pose.node, "scale", (0.,) * 3)):
                at = [plain_reads._box_component(pose, "anchor_box", i) for i in range(3)]
            if (owner := owner_of(pose)) is None:
                return at
            for A, b in filter(None, (scene_affine(owner), (linear_of(owner.node), owner.node.base("translation")))):
                at = affine_vector(inverse(A), [add(a, mul(-1., c)) for a, c in zip(at, b, strict=True)], (0., 0., 0.))
            return at

    def _box(self, edit, r, linear):
        with self._at(edit.first):
            pose = self.state.state(self.of[id(edit)].handles[id(r.node)])
            node = pose.node
            turned = node.copy()
            Frame(turned).edit(np.asarray(linear, dtype=float), node.base("translation"), None)
            with _edited(*((node, p, turned.base(p)) for p in TRANSFORM if p != "translation")):
                return plain_reads._box_component(pose, r.channel, r.component)

    # -- what they leave
    def _made_one(self, cuts) -> None:
        """Has the last of the cuts write what more than one of them moves or paints, and the others not."""
        made = []
        for nid in dict.fromkeys(n for e in self.edits for n in e.nodes):
            mine = [e for e in self.edits if nid in e.nodes]
            if len(mine) < 2 and nid not in self.rewritten:
                continue
            node, h = mine[0].nodes[nid], self.of[id(mine[0])].handles[nid]
            props = dict.fromkeys(p for e in mine for n, p in e.values if n == nid)
            pose = {}
            if any((nid, p) in e.values.keys() - e.alone.keys() for e in mine for p in props):
                try:
                    pose = self._pose(mine, nid, math.inf)
                except _UNKNOWN:
                    pass
                except Exception as e:  # noqa: BLE001 - a box that is not known at the script's line
                    cuts[-1].reason = f"could not be followed at the script's line ({type(e).__name__}: {e})"
            for prop in props:
                alone = [e for e in mine if (nid, prop) in e.alone]
                if not alone:
                    value = pose.get(prop) or (None,) * getattr(type(node), prop).components
                    made.append((h, prop, tuple(None if v is None else cuts[0]._number(v) for v in value), False))
                elif nid in self.rewritten:
                    made.append((h, prop, (None,) * getattr(type(node), prop).components, False))
                elif len(alone) > 1:  # edits of what it follows, which the compile takes only where each is by itself
                    base = _components(self.state.state(h).node.base(prop))
                    ends = [next(v for x, p, v, _ in self.of[id(e)].writes if x is h and p == prop) for e in alone]
                    made.append((h, prop, tuple(None if None in vs else sum((add(v, mul(-1., b)) for v in vs), b)
                                                for b, *vs in zip(base, *ends, strict=True)), False))
        writers = Counter((id(h), c.prop) for cut in cuts for h, c in cut.paints)
        for h, prop in {(id(h), c.prop): (h, c.prop) for cut in cuts for h, c in cut.paints}.values():
            if writers[id(h), prop] > 1:
                run = self.runs[id(h), prop]
                made.append((h, prop, run.number(math.inf) or (None,) * run.n, False))
        taken = {(id(h), prop) for h, prop, *_ in made}
        for cut in cuts:
            cut.writes = [w for w in cut.writes if w[3] or (id(w[0]), w[1]) not in taken]
        cuts[-1].writes += made


def _put(node, prop, value) -> None:
    value = _components(value)
    setattr(node, prop, value if len(value) > 1 else value[0])


class Cut:
    """An edit at full progress, whose rate end is proved by ScriptState, or on its way, `at` a share of its time, by the `rate` that something gives it."""

    def __init__(self, state, leaf, writing, at: float = 1., rate=None):
        self.writing, self.held, self.at, self.rate = writing, leaf.held, at, rate
        self.state, self.item = state, leaf.item
        play = state._play
        self.first = leaf.place is play or type(play) is Parallel and leaf.place._at is None and any(
            leaf.place is x for x in play.items)  # whether it starts as the play does
        self.handles = {}
        self.cache, self.known = {}, ({}, {})  # (what expressions share, captured and then resolved)
        self.moves = {}  # `Move`, by the id of the chain
        self.given, self.sums = Given(fold=True), _Sum()  # what the edits of a group's members share in those is worked out once
        self.reason = ""
        self.changes = []  # those of a place, a turn or a size, each with how it is written where not by a clip
        self.paints = []  # `(handle, change)` of any other property
        with settling(), plain_reads.Off(), plain_reads.at_cut(state, self):
            self.writes = list(self._writes())
            if (stood := vars(leaf.item).get("_acts_on")) is not None:
                vars(stood[0])["_paints_as"] = [(h, self._by_the_whole(its)) for h, its in stood[1]]

    def _by_the_whole(self, h) -> list:
        """For each outline of `h`, `{property: the numbers it is given}` where these go by more than its own paint (a gradient over
        all that it is drawn as by now, a width that is the whole's): what the film gives it too (`shapes.Shapes.as_the_whole`)."""
        ends = {}
        for x, c in self.paints:
            to = _components(self._end(x, c))
            if not any(r.node is c.node for r in reads_in([v for v in to if isinstance(v, X.Expr)])):
                ends.setdefault(id(c.node), {})[c.prop] = tuple(map(self._number, to))
        return [ends.get(id(m.node), {}) for m in h.family_members_with_points()]

    def _capture(self, e):
        from palladion.paint.node import LightPart, light_with
        from palladion.timeline.script_state import _contributors, _moves_whole, _placed, _placed_why

        if e.op != X.Op.Read:
            return None
        t = e.owner
        if isinstance(t, _StyleRead):
            mark = self.state.unknown.get(id(t.handle))
            if mark and t.name in mark.fields:
                raise _UNKNOWN
            record, key = undrawn_field(self.state.state(t.handle), t.name)
            return record[key]
        if not t.captured:
            return None  # resolve live controls together, including those in captured boxes
        if t.channel == "property" and "_follows" in t.node.__dict__:  # a figure's (`rig.reads.write`): nothing but its expressions
            return X.lift(_components(t.node.base(t.node.property_names()[t.property]))[t.component])
        if isinstance(t.node, LightPart) and id(t.node) not in self.handles and (h := self.inner.get(id(t.node))) is not None:
            word, own = light_with(h.node, t.node)
            if (mark := self.state.unknown.get(id(h))) and own & mark.fields.get(word, set()):
                raise _UNKNOWN
            return _components(self.state.inner(h, t.node).base("value"))[t.component]
        if t.channel == "property" and isinstance(t.node, Tracker) and id(t.node) not in self.handles:
            held, = self.state.resolve_controls((X.read(replace(t, captured=False)),), self.writing)
            if isinstance(held, X.Expr) and held.has_time:
                raise _UNKNOWN
            return held
        if (h := self.handles.get(id(t.node))) is None:
            owner = getattr(t.node, "_palladion_owner", None)  # of a figure, which its joints read for its place alone
            h = owner if getattr(type(owner), "_SETS_VALUES", False) else self._followed(t)
        if h is None:
            if t.channel == "world" and t.frame is None and "_moves_with" in t.node.__dict__:
                return self._lies(t.node)[t.component]  # what a hand has goes with that (`rig.holding`)
            if t.channel == "property" and self.state.of_node(t.node) is None and not (
                    self.state.updated or self.state._updater_seen):  # as it was made
                return self._as_found(_components(t.node.current(t.node.property_names()[t.property]))[t.component])
            raise _UNKNOWN
        start = self.state.state(h)
        layer = None if t.frame is None or t.frame is t.node else getattr(t.frame, "_palladion_owner", None)
        if layer is not None and not (t.frame is t.node.parent and t.component < 12 and t.channel == "world"):
            return self._inside(t, layer)
        own = t.frame is not None  # what the node itself holds: its turn and size, or its box in its own coordinates
        if own and not (t.frame is t.node.parent and t.component < 12 if t.channel == "world" else
                        t.frame is t.node and owner_of(start) is None):
            raise _UNKNOWN
        if t.channel == "property":
            prop = t.node.property_names()[t.property]
            mark = self.state.unknown.get(id(h))
            if mark and t.component in mark.fields.get(prop, ()):
                raise _UNKNOWN
            return self._as_found(_components(start.node.base(prop))[t.component])
        if t in self.cache:
            return self.cache[t]
        # A box reads the shape and owners; a world matrix reads only
        # the transform path. Never use the shadow's placeholder for a
        # component whose capture could not be proved.
        world = t.channel == "world"
        linear = world and t.component < 12
        for x in _contributors([h] if world else counted(h, reachable([h]))):
            mark = self.state.unknown.get(id(x))
            if mark and mark.fields.keys() & TRANSFORM:
                if not (linear and not mark.fields.keys() & (TRANSFORM - {"translation"})):
                    raise _UNKNOWN
        if not linear and (placed := _placed(h)) is not None and not _moves_whole(self.item.mobjects[0], placed):
            self.reason = _placed_why(h, placed)
            raise _UNKNOWN
        if own:
            value = _own(start, t)
        elif world:
            value = _world(start, t.component)
        elif t.channel in ("points_box", "anchor_box"):
            whole = id(start), t.channel  # read once for its six components, the edit's start being one state
            if whole not in self.cache:
                self.cache[whole] = start, plain_reads._box_groups(start, t.channel)
            value = plain_reads._box_component(start, t.channel, t.component, self.cache[whole][1])
        else:
            raise _UNKNOWN
        self.cache[t] = value = self._as_found(value)
        return value

    def _inside(self, t, layer):
        """What the captured read `t` of a part of `layer` finds in that (`mobject.inside`): as its owners up to the layer have
        it, or, of a part whose shadow stands in the scene by itself, what it has there taken back by how the layer lies."""
        from palladion.mobject.membership import _PROBE, _affine, owner_of
        from palladion.timeline.script_state import _contributors

        if t in self.cache:
            return self.cache[t]
        if (h := self.handles.get(id(t.node)) or self._followed(t)) is None:
            raise _UNKNOWN
        over = {id(layer), *map(id, _owners_above(layer))}
        for x in _contributors([h] if t.channel == "world" else counted(h, reachable([h]))):
            if id(x) not in over and (mark := self.state.unknown.get(id(x))) and mark.fields.keys() & TRANSFORM:
                raise _UNKNOWN
        start, held = self.state.state(h), self.state.state(layer)
        world, still = t.channel == "world", (None, None, None)
        drawn = [start] if world else plain_reads._drawing(start)

        def up(m) -> list:
            groups = Frame(m.node).map_groups([(_PROBE.copy(), still)]) if world else m._placed_local_groups(t.channel == "anchor_box")
            while (o := owner_of(m)) is not None and o.node is not held.node:
                groups, m = o._member_groups(m, groups), o
            return groups if o is not None else self._back(layer, held).map_groups(groups)

        groups = [g for m in drawn for g in up(m) if len(g[0])]
        if world:
            (a, off), = groups
            A, b = _affine(a, off)
            j, i = divmod(t.component, 4)
            value = float(j == 3) if i == 3 else b[i] if j == 3 else A[i, j]
        else:
            value = plain_reads._box_component(start, t.channel, t.component, groups)
        self.cache[t] = value = self._as_found(value)
        return value

    def _back(self, layer, held) -> Frame:
        """The way from the scene into `layer`, which is `held` here."""
        from palladion.timeline.script_state import _contributors

        if any((mark := self.state.unknown.get(id(x))) and mark.fields.keys() & TRANSFORM for x in _contributors([layer])):
            raise _UNKNOWN
        M = np.array([[_world(held, 4 * j + i) for j in range(4)] for i in range(3)], dtype=object)
        back, numbers_only = Frame(held.node), not any(isinstance(v, X.Expr) for v in M[:, :3].flat)
        back._M = inverse(M[:, :3].astype(float) if numbers_only else M[:, :3])
        back.t = affine_vector(back._M, [mul(-1., v) for v in M[:, 3]], (0., 0., 0.))
        return back

    def _followed(self, t):
        """The object outside this edit that the read `t` is of, or None where it, or how it stands, is not known."""
        if (h := self.state.of_node(t.node)) is None and (role := getattr(t, "role", None)) is not None:
            h = next((x for x in role.get_family() if x.node is t.node), None)
        return None if h is None or self.state._marked(h, whole=True, operand=True) else h

    def _as_found(self, value):
        """What was captured, where that follows others: as they stand here."""
        if not isinstance(value, X.Expr) or not value.has_time:
            return value

        def there(e):
            if e.op == X.Op.Read and not e.owner.captured and e.owner.channel in ("points_box", "anchor_box", "world"):
                return X.lift(self._capture(X.read(replace(e.owner, captured=True))))

        try:
            return X.replace_leaves(self.state.resolve_controls((value,), self.writing), there)[0]
        except _UNKNOWN:
            return value

    def _number(self, v):
        try:
            v = self._read(v)
        except _UNKNOWN:
            return None
        return None if isinstance(v, X.Expr) and v.has_param else float(v)

    def _read(self, v):
        """`v` with all that it reads as it is where the edit starts."""
        if isinstance(v, X.Expr):
            v = self._captured(v)
            if v.has_time or v.has_loop:
                raise _UNKNOWN
        return v

    def in_numbers(self, c):
        """The change `c` with what it reads in numbers, but for what it finds of its own property."""
        from .takeover import _said

        def said(values):
            read = [X.lift(self._read(v)) for v in values]
            return lambda p, cur: tuple(X.replace_leaves(read, lambda e: None if e.op != X.Op.Param else cur[
                e.index - 1] if e.index else p))

        finish = None if c.finish is None else said(_components(c.finish(tuple(
            X.param(i + 1) for i in range(getattr(type(c.node), c.prop).components)))))
        return SimpleNamespace(node=c.node, prop=c.prop, value=said(_said(c)), window=(0., 1.), by=(),
                               finish=None if finish is None else partial(finish, 1.))

    def _captured(self, v):
        v, = X.replace_leaves((v,), self._capture, done=self.known[0], fold=True)
        if v.has_time:  # a captured box or property may itself read a control
            v, = self.state.resolve_controls((v,), self.writing, self.known[1])
        return v

    def _end(self, h, change):
        if change.destination is not None and self.at == 1.:
            return change.destination
        prop = change.prop
        pose = self.state.state(h)
        # Lazy ink centring is part of the starting translation. Reading
        # the box later must not first install it after sampling the start.
        if prop == "translation" and isinstance(pose, Typeset):
            pose._typeset_frame()
        start = _components(pose.node.base(prop))
        mark = self.state.unknown.get(id(h))
        if mark and prop in mark.fields:
            start = tuple(h.node.read(prop, i) if i in mark.fields[prop] else x for i, x in enumerate(start))
        return change.value(self.at, start)

    def _settle(self, form) -> None:
        """Whether `form` is written at length, as its node and what that is drawn inside stand here."""
        def stand(node):
            h = self.handles.get(id(node), getattr(node, _owner_attr(), None))
            if h is None:
                return stands(node)
            mark = self.state.unknown.get(id(h))
            if mark and mark.fields.keys() & set(LINEAR):
                return form.own | form.above | {TILTED, DEEP}
            return stands(self.state.state(h).node)

        own, above = stand(form.node), [stand(n) for n in _chain(form.node)]
        held = frozenset() if (hand := hand_of(form.node)) is None or not (form.above or form.flat) else by_hand(self._lies(hand))
        form.general = not form.short or bool(form.own & own) or any(form.above & x for x in (*above, held))
        form.flat = form.flat and not (own | held | (frozenset() if form.card else frozenset().union(*above))) & {TILTED, DEEP}

    def _lies(self, hand) -> list:
        """How what a hand has in its group `hand` lies as this starts, which the compile is told too."""
        with self.state.as_it_begins(self):
            self.item.__dict__.setdefault("_held_at", {})[id(hand)] = lies = hand._moves_with.matrix_now()
        return lies

    def _base(self, node, prop):
        """What `node`'s `prop` is, or goes by, as the edit finds it: of what it leaves alone too, which a play before may have
        put elsewhere than beside what it was made to follow."""
        if (h := self.handles.get(id(node))) is None and (h := self.state.of_node(node)) is not None and prop in getattr(
                self.state.unknown.get(id(h)), "fields", ()):
            return node.base(prop)
        return (node if h is None else self.state.state(h).node).base(prop)

    def _left_at(self, node, prop, at) -> tuple | None:
        """What the plays before this line have left `node`'s `prop` at, where that is numbers."""
        if (h := self.handles.get(id(node)) or self.state.of_node(node)) is not None and prop in getattr(
                self.state.unknown.get(id(h)), "fields", ()):
            return None
        v = _components(self._base(node, prop))
        return None if any(isinstance(x, X.Expr) for x in v) else v

    def _map(self, h, change, item):
        """Resolve captures at this cut, but keep the map's input live."""
        from palladion.mobject.values import fold

        def value(p, *cur):
            return change.value(p, cur)

        if id(change.chain) not in self.moves:
            self.moves[id(change.chain)] = Move(item, change.chain, self._base, lay=self._left_at)
        edit, inputs = self.moves[id(change.chain)].expression(change, value, self.at)

        def found(node, prop, i):
            mark = self.state.unknown.get(id(x)) if (x := self.handles.get(id(node))) is not None else None
            return _UNKNOWN if mark and i in mark.fields.get(prop, ()) else X.lift(_components(self._base(node, prop))[i])

        given, n = [found(*its) for its in inputs], len(edit)
        for v in edit:
            try:
                v = self._captured(v)
                if v.has_time:
                    raise _UNKNOWN
                yield self.sums.left(fold(self.given((v,), given[:n], given[n:])[0]))
            except _UNKNOWN:
                yield None

    def _mapped(self, h, change, item) -> tuple:
        if change.prop in TRANSFORM:
            self.changes.append((change, "MAP"))
        return h, change.prop, tuple(self._map(h, change, item)), False

    def _writes(self):
        from palladion.animation.movement import MoveAlongPath
        from palladion.paint.node import nodes_of

        from .compile import resumes_binding
        from .script_state import _contributors

        if HELD[0]:
            from palladion.rig.together import told

            with self.state.as_it_begins(self):
                vars(self.item)["_goes_with"] = told(getattr(self.item, "mobjects", ()))  # for the compile too
        # Lower a private recording, never installing it on the score.
        item = copy.copy(self.item)
        if self.rate is not None:
            vars(item)["rate_func"] = self.rate
        if isinstance(item, AnimationBuilder):
            # _decide proved the chain ends at full progress, including
            # when a wrapper changed its rate. On its way it is asked for beside another (`together`).
            vars(item)["rate_func"] = lambda p, rate=item.rate_func: 1. if not isinstance(p, X.Expr) and p == 1. else rate(p)
            chain = item
        else:
            item._prepare()
            if isinstance(item, MoveAlongPath):
                # A path moving beside its follower fails the apart check.
                item._path_moves, item._path_shown, item._as_built = False, True, None
            chain = getattr(item, "target", None)

        self.casts = []
        family = reachable([*item._handles(), *([t] if (t := vars(item).get("tracker")) is not None else ())])
        self.handles = {id(h.node): h for h in _contributors(family) if h.node is not None}
        inner = self.inner = {id(n): h for h in self.handles.values() for n in nodes_of(h.node)}
        if chain is not None:
            for v in chain._views.views.values():
                h = v._real
                if h.node is not None:
                    self.handles[id(h.node)] = h
                self.casts += [(h, *said) for said in v.__dict__.get("_casts_become", ())]
                for prop in v.__dict__.get("_undrawn_paint", ()):
                    record, key = undrawn_field(v, prop)
                    yield h, prop, tuple(map(self._number, _components(record[key]))), True
        changes = item.changes()
        for form in {id(c.form): c.form for c in changes if c.form is not None}.values():
            self._settle(form)
        for change in changes:
            if change.prop in TRANSFORM and not change.silent and id(self.handles.get(id(change.node))) not in (
                    self.state.redrawn) and (change := left_to(change, (item,), self._base, outlines=self.state.outlines)) is None:
                continue  # its outline is drawn from what goes along
            if change.node.casts is not None or change.node.parent is not None and change.node.parent.casts is not None:
                continue  # of a shadow, a glow or a blur: said again of the state (`publish`)
            if (h := inner.get(id(change.node))) is not None:  # a colour of a shape's gradient, a value of a surface's light
                shadow = self.state.inner(h, change.node)
                if resumes_binding(shadow, change.prop):
                    continue  # it follows a value, which comes back at the end
                start = _components(shadow.base(change.prop))
                to = change.destination if change.destination is not None else change.value(1., start)
                yield h, (change.node, change.prop), tuple(map(self._number, to)), False
                continue
            h = self.handles[id(change.node)]
            if change.silent:
                self.changes.append((change, None))
                continue
            whole = change.form is not None and change.form.general and change.prop in LINEAR and not numbers(
                self.state.state(h).node)  # at length, each says what all of them are
            if whole or resumes_binding(self.state.state(h).node, change.prop):
                held = self.held.get(id(change.node), False)
                if held or not maps(item, change.prop):
                    continue  # the live value comes back at the end
                if held is None:
                    self.reason = self.reason or _HELD
                    yield h, change.prop, (None,) * len(_components(change.node.base(change.prop))), False
                else:
                    yield self._mapped(h, change, item)
                continue
            if moves_what_swings(item, change):
                yield self._mapped(h, change, item)
                continue
            if change.prop in TRANSFORM:
                self.changes.append((change, None))
            else:
                self.paints.append((h, change))
            yield h, change.prop, tuple(map(self._number, self._end(h, change))), False

    def publish(self):
        for h in {id(h): h for c, _ in self.changes if c.prop in ("angle", "rotation") and not c.silent
                  for h in (self.handles[id(c.node)],)}.values():
            self.state.turned.setdefault(id(h), []).append(self.item)
        with settling(), plain_reads.Off():
            for h, prop, result, style in self.writes:
                self.state.settle_field(self.item, h, prop, result, style, self.reason)
            for h, kind, given, changes in self.casts:
                restate(self.state.touch(h), kind, given, changes, h)
            for placed in vars(self.item).get("_placed_in", ())[-1:]:  # what `place_in` leaves an object knowing
                placed.settle(self.state, self.item.mobjects[0])
