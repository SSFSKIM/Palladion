"""The held end of a recorded path edit, before timing is solved.

Use the same per-carrier maps as the clip writer. A projected value is
known if the write persists and its inputs can be read at the common start.
For a released or skipped write, don't even demand its inputs. Keep local
geometry local: a live point is a literal under the node's world transform.
"""

from __future__ import annotations

from palladion import expr as X
from palladion.mobject import plain_reads
from palladion.mobject.animate import AnimationBuilder
from palladion.mobject.lowering import _placement_changes
from palladion.mobject.membership import owner_of
from palladion.mobject.vmobject import VMobject

TRANSFORM = frozenset(("translation", "angle", "rotation", "scale"))


class Cut:
    """One proved endpoint (the recorded chain at full progress)."""

    @classmethod
    def for_item(cls, state, item):
        if type(item) is not AnimationBuilder or item._layout_calls:
            return None
        from .script_state import _placed

        # An owning frame, layout or avoidance can carry an extra placement
        # that isn't in a path's local transform. Keep the owner's own replay.
        for v in item._views.views.values():
            h = v._real
            if _placed(h) is not None or owner_of(h) is not None:
                return None
            if (v._ops or v._paint or v._values) and not isinstance(h, VMobject):
                return None
        return cls(state, item)

    def __init__(self, state, item):
        self.state, self.item = state, item
        self.handles = {id(v._real.node): v._real for v in item._views.views.values() if v._real.node is not None}
        self.boxes = {}

    def _capture(self, e):
        if e.op != X.Op.Read:
            return None
        t = e.owner
        h = self.handles.get(id(t.node))
        if not t.captured or t.frame is not None or h is None:
            raise plain_reads._NotNumbers
        mark = self.state.unknown.get(id(h))
        start = self.state.state(h)
        if t.channel == "property":
            prop = t.node.property_names()[t.property]
            if mark and prop in mark.fields:
                raise plain_reads._NotNumbers
            value = start.node.base(prop)
            return value[t.component] if isinstance(value, tuple) else value
        if t.channel not in ("points_box", "anchor_box") or (mark and mark.fields & TRANSFORM):
            raise plain_reads._NotNumbers
        key = id(h), t.channel, t.component
        if key not in self.boxes:
            self.boxes[key] = plain_reads._base_box(start, t.channel, t.component)
        return self.boxes[key]

    def _numbers(self, values):
        if any(isinstance(x, X.Expr) for x in values):
            values = X.replace_leaves(values, self._capture)
            if any(v.has_time or v.has_runtime_input or v.has_param or v.has_loop for v in values):
                raise plain_reads._NotNumbers
        return tuple(map(float, values))

    def apply(self):
        from .compile import resumes_binding

        # Build every right hand side first: siblings read one start, even
        # when another carrier in the same chain writes the property.
        writes = []
        historical = self.state._scene().frame_clock == "manim"
        for v in self.item._views.views.values():
            h = v._real
            if h.node is None:
                for prop in v.__dict__.get("_undrawn_paint", ()):
                    value = v._style[prop]
                    try:
                        result = self._numbers(value if prop.endswith("color") else (value,))
                    except plain_reads._NotNumbers:
                        result = None
                    writes.append((h, prop, result))
                continue
            if not (v._ops or v._paint):
                continue
            current = self.state.state(h).node
            mark = self.state.unknown.get(id(h))
            targets = v._paint_targets()
            if v._ops:
                for change in _placement_changes(v, h.node, lambda p: 1.):
                    prop = change.prop
                    if resumes_binding(h.node, prop, historical=historical) or (mark and prop in mark.fields):
                        continue  # every placement is relative to the start
                    start = current.base(prop)
                    components = start if isinstance(start, tuple) else (start,)
                    targets.append((prop, change.value(1., components)))
            for prop, values in targets:
                if resumes_binding(h.node, prop, historical=historical):
                    continue
                try:
                    result = self._numbers(values)
                except plain_reads._NotNumbers:
                    result = None
                writes.append((h, prop, result))
        for h, prop, result in writes:
            self.state.settle_field(self.item, h, prop, result)
