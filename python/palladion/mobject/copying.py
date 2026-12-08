"""`copy()` (C3 AD2, the `copy` family): a new node with the same values and its own identity.

A copy of a handle is a new handle whose node, and each node of its family, is a new
core node with the same properties and resources, unkeyed (a key names one node, and
the original keeps it) and with no clips (the timeline acts on nodes it names). A
handle met twice in one family is copied once, so the copy shares as the original
does. Expressions are values and are shared.
"""

from __future__ import annotations

import copy
import weakref

import numpy as np

from palladion.core import Node
from palladion.expr import call_site


def copy_node(node: Node, memo: dict) -> Node:
    got = memo.get(id(node))
    if got is not None:
        return got
    new = copy.copy(node)
    memo[id(node)] = new
    new.key = None
    new.parent = None
    new.site = call_site()
    new._props = dict(node._props)
    new._clips = []
    for name, v in vars(node).items():
        if isinstance(v, np.ndarray):
            setattr(new, name, v.copy())
    new.__dict__.pop("_palladion_owner", None)  # the copy's owner, if any, registers itself
    new.children = []
    for c in node.children:
        child = copy_node(c, memo)
        child.parent = new
        new.children.append(child)
    return new


def _copy_value(v, memo: dict):
    from .handle import Mobject

    if isinstance(v, Mobject):
        return copy_handle(v, memo)
    if isinstance(v, Node):
        return copy_node(v, memo)
    if isinstance(v, np.ndarray):
        return v.copy()
    if isinstance(v, list):
        return [_copy_value(x, memo) for x in v]
    if isinstance(v, tuple) and any(isinstance(x, (Mobject, Node)) for x in v):
        return tuple(_copy_value(x, memo) for x in v)
    if isinstance(v, dict):
        return {k: _copy_value(x, memo) for k, x in v.items()}
    return v


def copy_handle(handle, memo: dict):
    got = memo.get(id(handle))
    if got is not None:
        return got
    new = copy.copy(handle)
    memo[id(handle)] = new
    for name, v in list(vars(handle).items()):
        new.__dict__[name] = {} if name == "_parents" else _copy_value(v, memo)
    for m in new.__dict__.get("_submobjects", ()):
        m._parents[id(new)] = weakref.ref(new)
    if new.node is not None and new._owns_members():
        from .membership import register_owner

        register_owner(new)
    return new


__all__ = ["copy_node", "copy_handle"]
