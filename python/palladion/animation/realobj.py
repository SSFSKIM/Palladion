"""Scratch experiment: real SDK dispatch plus a call-local edit journal.

No Python object graph traversal, handle clones, class swaps, or writes into the node
trees. Borrow the box/operation algebra as unbound functions, not a view hierarchy.
This spike supports flat paths, trackers, and non-owning collections, not layout,
typeset objects or rigid owners.
"""

import contextlib
import sys

import numpy as np

from palladion.mobject.animate import _View
from palladion.mobject.lowering import _placement_changes
from palladion.mobject.stepping import step
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.theme.colors import _computed

from . import bake, running, updaters
from .updaters import UpdaterRefused, _updater_name, _where


class _Ops:
    """A transform log, never a mobject, never used as a method's self by user code."""
    _shift_own = _View._shift_own
    _affine_own = _View._affine_own
    _box = _View._box
    _turned_box = _View._turned_box
    _owner_views = _View._owner_views

    def __init__(self, frame, handle):
        self._real, self._vs = handle, frame
        self._ops, self._turned = [], False


class _Reads(running.ConcreteReads):
    """Remember unserved reads even if Python only inspected an expression's type."""
    def __init__(self, source):
        super().__init__(source)
        self.missing = self.denied = None
        self._boxes = {}

    def admit(self, keys):
        # M1's source predates compound reads. A Y source would require this entry:
        # classify every clip in the transitive reach before any lookup or cache hit.
        check = getattr(self.source, "admit", None)
        if check is not None:
            try:
                check(tuple(keys))
            except Exception as err:
                self.denied = err
                raise

    def box(self, node, anchors, frame=None):
        key = id(node), anchors, id(frame)
        if key not in self._boxes:
            self._boxes[key] = super().box(node, anchors, frame)
        return self._boxes[key]

    def prop(self, node, prop):
        try:
            v = super().prop(node, prop)
        except Exception as err:
            self.denied = err
            raise
        if v is None and self.missing is None:
            self.missing = (node, prop)
        return v

    def check(self):
        if self.denied is not None:
            raise self.denied
        if self.missing is not None:
            n, prop = self.missing
            raise bake._diagnostic("BAKE_ANIMATED_READ", f"{_updater_name(bake._STEP.fn)} reads {prop} of "
                                   f"{bake._node_text(n)}, which the source cannot serve.", bake._site(bake._STEP.fn))


class Frame:
    captured = False
    adopted_by = {}

    def __init__(self, source, extra):
        self.reads = _Reads(source)
        self.builder = updaters._Chain()
        self.views = {}  # id(handle) -> _Ops; spelling for mobject.lowering
        self.turning = []
        self.targets, self.owners = {}, {}
        self.extra = extra

    def view(self, h):
        log = self.views.get(id(h))
        if log is None:
            from palladion.core.nodes import Path
            from palladion.mobject.membership import _is_root, owner_of

            node = h.node
            if type(node) is not Path or owner_of(h) is not None or node.children or (
                    node.parent is not None and not _is_root(node.parent)):
                raise UpdaterRefused(f"baked transform or bounds of {h!r} needs path geometry in the scene frame")
            if any(c.prop.name in ("geometry", "trim_start", "trim_end", "dash_offset") for c in node.clips()):
                raise bake._diagnostic("BAKE_ANIMATED_READ", f"unserved geometry on {h!r}")
            self.views[id(h)] = log = _Ops(self, h)
        return log

    def boxes(self, h, which):
        logs = [self.view(m) for m in h._carriers()]
        self.reads.admit((log._real.node, p) for log in logs for p in running._TRANSFORM)
        return [log._box(which) for log in logs]

    def path(self, h):
        ops = self.view(h)._ops
        self.reads.admit((h.node, p) for p in running._TRANSFORM)
        mat = self.reads.world(h.node)
        self.reads.check()
        mat = np.reshape(mat, (4, 4), order="F")
        pts = h._pts @ mat[:3, :3].T + mat[:3, 3]
        for kind, *data in ops:
            if kind == "shift":
                pts = pts + data[0]
            else:
                L, about = data[:2]
                pts = (pts - about) @ L.T + about
        return pts, (None, None, None)

    def affine(self, h, L, about):
        if L is None:
            raise UpdaterRefused(f"baked geometry edit of {h!r} needs per-frame paths")
        self.view(h)._affine_own(None, L, about)

    def get(self, h, prop):
        n = h.node
        if n is None:
            return h._style[prop]
        key = (id(n), prop)
        if key in self.targets:
            return self.targets[key][1]
        self.reads.admit([(n, prop)])
        comps = self.reads.prop(n, prop)
        if comps is None:
            self.reads.check()
        if prop == "value":
            return comps
        if prop.endswith("color"):
            return _computed(comps)
        return comps[0] / STROKE_WIDTH_UNIT if prop == "stroke_width" else comps[0]

    def put(self, h, prop, value):
        n = h.node
        if n is None:
            h._style[prop] = value
            return
        if prop != "value" and (not h._paints() or any(x is not n for x in h._paint_nodes())):
            raise UpdaterRefused(f"baked {prop} of {h!r} needs non-path paint")
        self.targets[(id(n), prop)] = (n, value)
        self.owners[id(n)] = h

    def changes(self):
        for log in self.views.values():
            if not log._ops:
                continue
            n = log._real.node
            self.owners[id(n)] = log._real
            for c in _placement_changes(log, n, lambda p: p):
                yield c
        for (_, prop), (node, v) in self.targets.items():
            comps = tuple(v) if prop == "value" or prop.endswith("color") else (
                v * STROKE_WIDTH_UNIT if prop == "stroke_width" else v,)
            yield updaters_change(node, prop, comps, self.builder)

    def writes(self, fn, frame, targets):
        changes = list(self.changes())
        if targets is not None:
            targets({(id(c.node), c.prop): c.node for c in changes}, fn)
        out = {}
        for c in changes:
            n, prop = c.node, c.prop
            if (id(n), prop) in self.targets:
                # Absolute write. Do not even ask Y for the overwritten value.
                s = (0.,) * n._prop(prop).components
            else:
                self.reads.admit([(n, prop)])
                s = self.reads.prop(n, prop)
                if s is None:
                    s = tuple(n.read(prop, i) for i in range(n._prop(prop).components))
                # Standard lowering checks the construction base. Here an earlier step
                # may itself have turned the path, or a source may carry a tilt.
                if prop == "angle" or c.stretches or c.deepens:
                    q = self.reads.prop(n, "rotation")
                    self.reads.check()
                    if any(q[:3]) or (c.stretches and self.reads.prop(n, "angle") != (0.,)):
                        raise UpdaterRefused(f"baked edit of {n.key!r} could require a shear or tilt")
            out[(id(n), prop)] = (n, bake._value(c, s, fn, n, frame))
        self.reads.check()
        return out


def updaters_change(node, prop, comps, builder):
    from palladion.mobject.animate import _toward_changes

    return _toward_changes(builder, 0, 1, node, [(prop, comps)])[0]


class _Field:
    """Spike only: use SDK field descriptors for base-only fields, not __getattribute__
    emulation. Their guards survive a delegating author __setattr__ (even object.__setattr__).
    The only mutable SDK-only values needed here are undrawn style and sheen.
    """
    def __init__(self, name):
        self.name = name

    def __get__(self, h, cls=None):
        if h is None:
            return self
        d = object.__getattribute__(h, "__dict__")
        f = step.get()
        if f is not None:
            if self.name != "sheen_direction":
                caller = sys._getframe(1)
                while caller.f_code.co_name == "__getattribute__":
                    caller = caller.f_back
                if not updaters._internal(caller.f_code.co_filename):
                    if self.name != "node":
                        raise UpdaterRefused(f"a baked call reads SDK state {self.name} of {h!r}; use its getters")
                    fn = bake._STEP.fn
                    site = (caller.f_code.co_filename, caller.f_lineno)
                    raise UpdaterRefused(f"{_updater_name(fn)} reaches the node behind {h!r} at {_where(site)} "
                                         "while it steps; a node holds compile state. Change and read the object "
                                         "through its methods (set_x, get_x, set_fill, ...).")
            if self.name in ("_style", "_background", "sheen_direction", "_members_view"):
                key = (id(h), self.name)
                if key not in f.extra and self.name in d:
                    v = d[self.name]
                    f.extra[key] = v if self.name == "_members_view" else v.copy()
                if key in f.extra:
                    return f.extra[key]
        try:
            return d[self.name]
        except KeyError:
            raise AttributeError(self.name) from None

    def __set__(self, h, value):
        f = step.get()
        if f is None:
            object.__getattribute__(h, "__dict__")[self.name] = value
            return
        if self.name in ("sheen_direction", "_members_view"):
            caller = sys._getframe(1)
            while caller.f_code.co_name == "__setattr__":
                caller = caller.f_back
            if updaters._internal(caller.f_code.co_filename):
                f.extra[(id(h), self.name)] = value
                return
        raise UpdaterRefused(f"a baked call sets {self.name} on {h!r}, which the SDK keeps for the object itself")


@contextlib.contextmanager
def _active(frame):
    from palladion.mobject.handle import Mobject

    names = ("node", "_z_index", "_pts", "_style", "_background", "sheen_direction", "_members_view",
             "_alias", "_alias_closed", "_submobjects", "_parents", "_visible")
    assert not any(n in vars(Mobject) for n in names)
    token = step.set(frame)
    try:
        for n in names:
            setattr(Mobject, n, _Field(n))
        yield
    finally:
        step.reset(token)
        for n in names:
            delattr(Mobject, n)


class Builder:
    def __init__(self, source, targets=None):
        self.source, self.targets = source, targets
        self.extra = {}

    def call(self, handle, steps, frame):
        f = Frame(self.source, self.extra)
        who = lambda: _updater_name(bake._STEP.fn)
        try:
            with running.concrete(f.reads), _active(f), bake._guards(who), bake._animated_reads(who):
                for fn, dt in steps:
                    bake._STEP.fn = fn
                    fn(handle) if dt is None else fn(handle, dt)
                return f.writes(fn, frame, self.targets)
        finally:
            bake._STEP.fn = None

    def run_do(self, item):
        f = Frame(self.source, self.extra)
        try:
            with running.concrete(f.reads), _active(f), bake._guards(item._text), bake._animated_reads(item._text):
                bake._STEP.fn = item.fn
                item.fn(*item.args, **item.kwargs)
                c = next(f.changes(), None)
                if c is not None:
                    raise bake._diagnostic("BASE_EDIT_AFTER_TIMELINE",
                                           f"{item._text()} at {_where(item.site)} changes the {c.prop} of "
                                           f"{f.owners[id(c.node)]!r}, the base of a handle the timeline took; a Do "
                                           "changes only the Python state a bake reads.", item.site)
                f.reads.check()
        finally:
            bake._STEP.fn = None
