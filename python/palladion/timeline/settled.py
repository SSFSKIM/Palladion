"""Held end of a proved edit, before timing is solved.

Lower the same views as the clip writer. Evaluate all persistent channels
against one start, then publish them together. A capture with no number
here is *unknown*, never a live expression in a snapshot. Authored live
bindings and local geometry survive because released channels aren't written.
"""

from __future__ import annotations

import copy

from palladion import expr as X
from palladion.mobject import plain_reads
from palladion.mobject.animate import AnimationBuilder, _StyleRead
from palladion.mobject.handle import settling
from palladion.mobject.lowering import _base_frame
from palladion.mobject.membership import reachable
from palladion.mobject.typeset import Typeset

TRANSFORM = frozenset(("translation", "angle", "rotation", "scale"))
_UNKNOWN = plain_reads._NotNumbers


def _components(value):
    return value if isinstance(value, tuple) else (value,)


class Cut:
    """An edit at full progress. Its rate end is proved by ScriptState."""

    def __init__(self, state, item, writing):
        self.writing = writing
        self.state, self.item = state, item
        self.handles = {}
        self.cache = {}
        self.reason = ""
        with settling(), plain_reads.Off():
            self.writes = list(self._writes())

    def _held(self, e):
        if e.op != X.Op.Read:
            return None
        t = e.owner
        h = self.state.controls.get(id(t.node))
        if (h is None or id(t.node) in self.writing or t.channel != "property" or
                t.property != type(h.node).value.pid or h.node.clips("value") or
                self.state._marked(h, whole=True, operand=True)):
            raise _UNKNOWN
        return self.state.state(h).node.base("value")[t.component]

    def _capture(self, e):
        from .script_state import _contributors, _moves_whole, _placed, _placed_why

        if e.op != X.Op.Read:
            return None
        t = e.owner
        if isinstance(t, _StyleRead):
            mark = self.state.unknown.get(id(t.handle))
            if mark and t.name in mark.fields:
                raise _UNKNOWN
            return self.state.state(t.handle)._style[t.name]
        if not t.captured:
            return self._held(e)
        h = self.handles.get(id(t.node))
        if t.frame is not None or h is None:
            raise _UNKNOWN
        start = self.state.state(h)
        if t.channel == "property":
            prop = t.node.property_names()[t.property]
            mark = self.state.unknown.get(id(h))
            if mark and t.component in mark.fields.get(prop, ()):
                raise _UNKNOWN
            return _components(start.node.base(prop))[t.component]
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
        if world:
            W, b = _base_frame(start.node)
            col, row = divmod(t.component, 4)
            if row == 3:
                value = float(col == 3)
            elif linear and W is not None:
                value = W[row, col]
            elif not linear and b is not None:
                value = b[row]
            elif not linear and start.node.parent is None:
                value = start.node.base("translation")[row]
            else:
                raise _UNKNOWN
        elif t.channel in ("points_box", "anchor_box"):
            value = plain_reads._box_component(start, t.channel, t.component)
        else:
            raise _UNKNOWN
        self.cache[t] = value
        return value

    def _number(self, v):
        if isinstance(v, X.Expr):
            try:
                v, = X.replace_leaves((v,), self._capture)
                if v.has_time:  # a captured box or property may itself read a control
                    v, = X.replace_leaves((v,), self._held)
            except _UNKNOWN:
                return None
            if v.has_time or v.has_runtime_input or v.has_param or v.has_loop:
                return None
        return float(v)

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

    def _writes(self):
        from palladion.animation.movement import MoveAlongPath

        from .compile import resumes_binding
        from .script_state import _contributors

        # Lower a private recording, never installing it on the score.
        item = copy.copy(self.item)
        if isinstance(item, AnimationBuilder):
            # _decide proved the chain ends at full progress, including
            # when a wrapper changed its rate.
            vars(item)["rate_func"] = lambda p: 1.
            if item._layout_calls:
                raise _UNKNOWN("layout key poses are placed at build")
            chain = item
        else:
            item._prepare()
            if isinstance(item, MoveAlongPath):
                # A path moving beside its follower fails the apart check.
                item._path_moves, item._as_built = False, None
            chain = getattr(item, "target", None)

        family = reachable(item._handles())
        self.handles = {id(h.node): h for h in _contributors(family) if h.node is not None}
        if chain is not None:
            for v in chain._views.views.values():
                h = v._real
                if h.node is not None:
                    self.handles[id(h.node)] = h
                for prop in v.__dict__.get("_undrawn_paint", ()):
                    yield h, prop, tuple(map(self._number, _components(v._style[prop]))), True
        historical = self.state._scene().frame_clock == "manim"
        for change in item.changes():
            if resumes_binding(change.node, change.prop, historical=historical):
                continue
            h = self.handles[id(change.node)]
            yield h, change.prop, tuple(map(self._number, self._end(h, change))), False

    def publish(self):
        with settling(), plain_reads.Off():
            for h, prop, result, style in self.writes:
                self.state.settle_field(self.item, h, prop, result, style, self.reason)
