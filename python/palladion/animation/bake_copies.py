"""State kept by the copies of one fixed-family Transform (Manim CE 0.20.1).

An updater copied with a bound method has a new self. A copied function keeps
its closure. Both may write *outside* the family: an object kept on the copied
self is private; a captured original is not. A copy of a target inherits its
values but not subsequent edits. Only starting_mobject and target_copy feed the
interpolation, though target_mobject's updater has observable side effects too.
"""

from __future__ import annotations

from copy import deepcopy

from palladion.core import Node
from palladion.mobject.copying import copy_handle

from . import bake
from .updaters import UpdaterRefused


class Copy:
    """A handle graph and the memo that binds its updaters, for one play role."""

    def __init__(self, root, handles):
        self.memo = {}
        self.root = copy_handle(root, self.memo)
        # copy_handle deals with SDK nodes, ownership and weak references. Use
        # Python's deepcopy for the author's state (including aliases), sharing
        # the same memo with the updater list as Mobject.__deepcopy__ does.
        for h in handles:
            cloned = self.memo.get(id(h))
            if cloned is None:
                continue
            own = bake.sdk_names(type(h))
            for name, value in vars(h).items():
                if name not in own and name != "_updaters" and not name.startswith("_palladion"):
                    setattr(cloned, name, deepcopy(value, self.memo))

    def bind(self, handle, steps):
        return self.memo[id(handle)], [(deepcopy(fn, self.memo), dt) for fn, dt in steps]


def refused(item, why):
    from .updaters import _play, _where

    return UpdaterRefused(
        f"{_play(item)} at {_where(item.site)} runs beside an updater: {why}. "
        "Take the updater off for that play with RemoveUpdater before and AddUpdater after it. "
        "This changes the picture when the updater would move or repaint the object during the play.")


class Transform:
    """Per-role working values, in the coordinate space of the original nodes."""

    def __init__(self, loop, item, offset):
        self.loop, self.item = loop, item
        self.source = loop.working
        self.roles = {}
        self.nodes = [h.node for h in item.mobject.get_family() if h.node is not None]
        self.start = {}
        self.end = {}
        for node in self.nodes:
            key = id(node), "translation"
            current = self.source.values.get(key)
            if current is None:
                current = node.base("translation")
            self.start[node] = tuple(float(x) for x in current)
            self.end[node] = tuple(x + d for x, d in zip(self.start[node], offset, strict=True))

    def make(self, role):
        if role in self.roles:
            return
        child = role == "target_copy" and "target" in self.roles
        parent = self.roles["target"] if child else None
        root = parent.root if child else self.item.mobject
        cp = Copy(root, root.get_family())
        self.roles[role] = cp
        if child:
            # CopyRef refers to the original member and function, not their
            # counterparts on the already cloned target.
            for key, value in parent.memo.items():
                if id(value) in cp.memo:
                    cp.memo[key] = cp.memo[id(value)]
        # A handle reached through an attribute (m.other) goes into the same
        # deepcopy memo as m, but its node is not interpolated into m's family.
        for value in cp.memo.values():
            if isinstance(value, Node):
                self.loop.private[id(value)] = None, role
        for node in self.nodes:
            clone = cp.memo[id(node)]
            self.loop.private[id(clone)] = node, role
            start = self.start if role == "start" else self.end
            self.source.write(clone, "translation", start[node], self.source.frame)

    def bind(self, ref, run, steps):
        return self.roles[ref.kind].bind(run.handle, steps)

    def interpolate(self, progress):
        t = float(self.item.alpha(progress))
        for node in self.nodes:
            a, b = self.start[node], self.end[node]
            for role in ("start", "target_copy"):
                cp = self.roles.get(role)
                if cp is not None:
                    current = self.source.values[id(cp.memo[id(node)]), "translation"]
                    if role == "start":
                        a = current
                    else:
                        b = current
            value = tuple(x * (1 - t) + y * t for x, y in zip(a, b, strict=True))
            self.source.write(node, "translation", value, self.source.frame)
