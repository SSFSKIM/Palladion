"""Held end of a proved edit, before timing is solved.

Lower the same views as the clip writer. Evaluate all persistent channels
against one start, then publish them together. A capture with no number
here is *unknown*, never a live expression in a snapshot. A map changes the
binding itself; a released channel leaves it alone.
"""

from __future__ import annotations

import copy
from dataclasses import replace
from functools import partial
from types import SimpleNamespace

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject import plain_reads
from palladion.mobject.animate import AnimationBuilder, _StyleRead
from palladion.mobject.effects import restate
from palladion.mobject.handle import settling
from palladion.core.properties import LINEAR
from palladion.mobject.form import DEEP, TILTED, stands
from palladion.mobject.frame import Frame, add, affine_vector, inverse, linear_of, matmul3, mul, numbers, stand_plain
from palladion.mobject.lowering import _chain, _owner_attr
from palladion.mobject.membership import owner_of, reachable, scene_affine, scene_linear
from palladion.mobject.style import undrawn_field
from palladion.mobject.typeset import Typeset

from .animation import TRANSFORM, Parallel
from .mapped import Move, left_to, maps, moves_what_swings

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
    t = h.node.base("translation")
    above = scene_affine(h)
    if above is None:
        return t[row]
    A, b = above
    value = b[row]
    for k in range(3):
        value = add(value, mul(A[row, k], t[k]))
    return value


def _own(h, t):
    node = h.node
    if t.channel == "world":
        col, row = divmod(t.component, 4)
        return linear_of(node)[row, col]
    held = {p: node.base(p) for p in TRANSFORM}
    try:
        node.translation = (0., 0., 0.)
        stand_plain(node)
        return plain_reads._box_component(h, t.channel, t.component)
    finally:
        for p, v in held.items():
            setattr(node, p, v if len(_components(v)) > 1 else _components(v)[0])


def _edited(node, read, **held):
    """What `read()` gives with other values of `node`'s own."""
    before = {p: node.base(p) for p in held}
    try:
        for p, v in held.items():
            setattr(node, p, v)
        return read()
    finally:
        for p, v in before.items():
            setattr(node, p, v if len(_components(v)) > 1 else _components(v)[0])


def together(state, cuts, lengths) -> list | None:
    """What edits that start together leave of the places, turns and sizes that more than one of them moves, by the
    compile's own rule (`moves.Together`): `(handle, property, value, False)` of each. `lengths` are how many frames they
    last. None where one makes another stand still."""
    from . import moves

    def at(c, cut, p, *cur):
        ended = not isinstance(p, X.Expr) and p == 1.
        if not isinstance(p, X.Expr) and 0. < p < 1. and not cut.first:  # a wrapper has a clock of its own
            cut.reason = "goes by where another animation of the play has brought its object on the way"
            raise _UNKNOWN
        return tuple(c.finish(cur) if c.finish is not None and ended else c.value(p, cur))

    edits, of, handles = [], {}, {}
    linear = [{id(c.node) for c, _ in cut.changes if c.prop in LINEAR and not c.silent} for cut in cuts]
    rewritten = set()  # what stands otherwise than each edit by itself found
    for i, cut in enumerate(cuts):  # what another turns or sizes meanwhile
        if others := set().union(*(x for j, x in enumerate(linear) if j != i)):
            for form in {id(c.form): c.form for c, _ in cut.changes if c.form is not None}.values():
                if not form.general and any(id(n) in others for n in (form.node, *_chain(form.node))):
                    form.general = True
                    rewritten.add(id(form.node))
    for i, (cut, length) in enumerate(zip(cuts, lengths, strict=True)):
        handles.update(cut.handles)
        edit = moves.Edit(cut.item, None, 0, length, index=i, by=(cut.item,))
        for c, alone in cut.changes:
            if c.silent:
                continue
            edit.takes(c.node, c.prop, partial(at, c, cut), adds=c.adds, alone=alone)
            if c.stops is not None:
                return None
        edits.append(edit)
        of[id(edit)] = cut

    def start(node, prop):
        h = handles[id(node)]
        pose = state.state(h)
        if prop == "translation" and isinstance(pose, Typeset):
            pose._typeset_frame()
        if (mark := state.unknown.get(id(h))) and prop in mark.fields:
            raise _UNKNOWN
        return _components(pose.node.base(prop))

    def capture(edit, e):
        got = of[id(edit)]._capture(e)
        return e if got is None else got

    def place(edit, node):
        pose = state.state(handles[id(node)])
        at = _edited(pose.node, lambda: [plain_reads._box_component(pose, "anchor_box", i) for i in range(3)],
                     scale=(0., 0., 0.))
        if (above := scene_affine(pose)) is None:
            return at
        return affine_vector(inverse(above[0]), [add(a, mul(-1., b)) for a, b in zip(at, above[1], strict=True)], (0., 0., 0.))

    def box(edit, r, linear):
        pose = state.state(handles[id(r.node)])
        node = pose.node
        turned = node.copy()
        Frame(turned).edit(np.asarray(linear, dtype=float), node.base("translation"), None)
        return _edited(node, lambda: plain_reads._box_component(pose, r.channel, r.component),
                       **{p: turned.base(p) for p in TRANSFORM if p != "translation"})

    out = []
    found = SimpleNamespace(start=start, capture=capture, place=place, box=box)
    for nid in dict.fromkeys(n for e in edits for n in e.nodes):
        mine = [e for e in edits if nid in e.nodes]
        if len(mine) < 2 and nid not in rewritten:
            continue
        node, h = mine[0].nodes[nid], handles[nid]
        props = dict.fromkeys(p for e in mine for n, p in e.values if n == nid)
        pose = {}
        if any((nid, p) in e.values.keys() - e.alone.keys() for e in mine for p in props):
            try:
                pose = moves.Together(node, mine, found).pose(when=moves.END)
            except _UNKNOWN:
                pass
            except Exception as e:  # noqa: BLE001 - a box that is not known at the script's line
                cuts[-1].reason = f"could not be followed at the script's line ({type(e).__name__}: {e})"
        for prop in props:
            alone = [e for e in mine if (nid, prop) in e.alone]
            if not alone:
                value = pose.get(prop) or (None,) * getattr(type(node), prop).components
                out.append((h, prop, tuple(None if v is None else cuts[0]._number(v) for v in value), False))
            elif nid in rewritten:
                out.append((h, prop, (None,) * getattr(type(node), prop).components, False))
            elif len(alone) > 1:  # edits of what it follows, which the compile takes only where each is by itself
                base = _components(state.state(h).node.base(prop))
                ends = [next(v for x, p, v, _ in of[id(e)].writes if x is h and p == prop) for e in alone]
                out.append((h, prop, tuple(None if None in vs else sum((add(v, mul(-1., b)) for v in vs), b)
                                           for b, *vs in zip(base, *ends, strict=True)), False))
    return out


class Cut:
    """An edit at full progress. Its rate end is proved by ScriptState."""

    def __init__(self, state, leaf, writing):
        self.writing, self.held = writing, leaf.held
        self.state, self.item = state, leaf.item
        play = state._play
        self.first = leaf.place is play or type(play) is Parallel and leaf.place._at is None and any(
            leaf.place is x for x in play.items)  # whether it starts as the play does
        self.handles = {}
        self.cache, self.known = {}, ({}, {})  # (what expressions share, captured and then resolved)
        self.reason = ""
        self.changes = []  # those of a place, a turn or a size, each with how it is written where not by a clip
        with settling(), plain_reads.Off(), plain_reads.at_cut(state, self):
            self.writes = list(self._writes())

    def _capture(self, e):
        from .script_state import _contributors, _moves_whole, _placed, _placed_why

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
        if t.channel == "property" and isinstance(t.node, Tracker):
            held, = self.state.resolve_controls((X.read(replace(t, captured=False)),), self.writing)
            if isinstance(held, X.Expr) and held.has_time:
                raise _UNKNOWN
            return held
        h = self.handles.get(id(t.node))
        if h is None:
            owner = getattr(t.node, "_palladion_owner", None)  # of a figure, which its joints read for its place alone
            h = owner if getattr(type(owner), "_SETS_VALUES", False) else self._followed(t)
        if h is None:
            if t.channel == "property" and self.state.of_node(t.node) is None and not (
                    self.state.updated or self.state._updater_seen):  # as it was made
                return self._as_found(_components(t.node.current(t.node.property_names()[t.property]))[t.component])
            raise _UNKNOWN
        start = self.state.state(h)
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
        for x in _contributors([h] if world else reachable([h])):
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
            value = plain_reads._box_component(start, t.channel, t.component)
        else:
            raise _UNKNOWN
        self.cache[t] = value = self._as_found(value)
        return value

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
        if isinstance(v, X.Expr):
            try:
                v = self._captured(v)
            except _UNKNOWN:
                return None
            if v.has_time or v.has_param or v.has_loop:
                return None
        return float(v)

    def _captured(self, v):
        v, = X.replace_leaves((v,), self._capture, done=self.known[0])
        if v.has_time:  # a captured box or property may itself read a control
            v, = self.state.resolve_controls((v,), self.writing, self.known[1])
        return v

    def _end(self, h, change):
        if change.destination is not None:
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
        return change.value(1., start)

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
        form.general = not form.short or bool(form.own & own) or any(form.above & x for x in above)
        form.flat = form.flat and not (own | (frozenset() if form.card else frozenset().union(*above))) & {TILTED, DEEP}

    def _map(self, h, change, item):
        """Resolve captures at this cut, but keep the map's input live."""
        from palladion.mobject.values import fold

        def binding(node, prop):
            x = self.handles.get(id(node))
            return (node if x is None else self.state.state(x).node).base(prop)

        def value(p, *cur):
            return change.value(p, cur)

        edit, inputs = Move(item, change.chain, binding).expression(change, value, 1.)

        def substitute(e):
            if e.op == X.Op.Param:
                node, prop, i = inputs[e.index - 1]
                x = self.handles.get(id(node))
                mark = self.state.unknown.get(id(x)) if x is not None else None
                if mark and i in mark.fields.get(prop, ()):
                    raise _UNKNOWN
                return _components(binding(node, prop))[i]

        for v in edit:
            try:
                v = self._captured(v)
                if v.has_time:
                    raise _UNKNOWN
                yield fold(X.replace_leaves((v,), substitute)[0])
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

        # Lower a private recording, never installing it on the score.
        item = copy.copy(self.item)
        if isinstance(item, AnimationBuilder):
            # _decide proved the chain ends at full progress, including
            # when a wrapper changed its rate. On its way it is asked for beside another (`together`).
            vars(item)["rate_func"] = lambda p, rate=item.rate_func: 1. if not isinstance(p, X.Expr) and p == 1. else rate(p)
            chain = item
        else:
            item._prepare()
            if isinstance(item, MoveAlongPath):
                # A path moving beside its follower fails the apart check.
                item._path_moves, item._as_built = False, None
            chain = getattr(item, "target", None)

        self.casts = []
        family = reachable([*item._handles(), *([t] if (t := vars(item).get("tracker")) is not None else ())])
        self.handles = {id(h.node): h for h in _contributors(family) if h.node is not None}
        inner = {id(n): h for h in self.handles.values() for n in nodes_of(h.node)}
        if chain is not None:
            for v in chain._views.views.values():
                h = v._real
                if h.node is not None:
                    self.handles[id(h.node)] = h
                self.casts += [(h, *said) for said in v.__dict__.get("_casts_become", ())]
                for prop in v.__dict__.get("_undrawn_paint", ()):
                    record, key = undrawn_field(v, prop)
                    yield h, prop, tuple(map(self._number, _components(record[key]))), True
        def base(node, prop):
            h = self.handles.get(id(node))
            return (node if h is None else self.state.state(h).node).base(prop)

        changes = item.changes()
        for form in {id(c.form): c.form for c in changes if c.form is not None}.values():
            self._settle(form)
        for change in changes:
            if change.prop in TRANSFORM and not change.silent and id(self.handles.get(id(change.node))) not in self.state.redrawn and (change := left_to(
                    change, (item,), base, outlines=self.state.outlines)) is None:
                continue  # its outline is drawn from what goes along
            if change.node.casts is not None or change.node.parent is not None and change.node.parent.casts is not None:
                continue  # of a shadow, a glow or a blur: said again of the state (`publish`)
            if id(change.node) in inner:  # a colour of a shape's gradient
                if resumes_binding(change.node, change.prop):
                    continue  # it follows a value, which comes back at the end
                h, shadow = inner[id(change.node)], self.state.inner(inner[id(change.node)], change.node)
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
            yield h, change.prop, tuple(map(self._number, self._end(h, change))), False

    def publish(self):
        with settling(), plain_reads.Off():
            for h, prop, result, style in self.writes:
                self.state.settle_field(self.item, h, prop, result, style, self.reason)
            for h, kind, given, changes in self.casts:
                restate(self.state.touch(h), kind, given, changes, h)
            for placed in vars(self.item).get("_placed_in", ())[-1:]:  # what `place_in` leaves an object knowing
                placed.settle(self.state, self.item.mobjects[0])
