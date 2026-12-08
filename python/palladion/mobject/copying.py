"""`copy()` (C3 AD2, the `copy` family): a new node with the same values and its own identity.

A copy of a handle is a new handle whose node, and each node of its family, is a new
core node with the same properties and resources, unkeyed (a key names one node, and
the original keeps it) and with no clips (the timeline acts on nodes it names). A
handle met twice in one family is copied once, so the copy shares as the original
does. Expressions are values and are shared.
"""

from __future__ import annotations

import copy

import numpy as np

from palladion.core import Node


def copy_node(node: Node, memo: dict) -> Node:
    """The core's copy of `node` (`Node.copy()`: detached, unkeyed, no clips, its children
    copied in order), each node of it recorded in `memo` against its original, so a
    handle met again in the family (an owner's member) finds its node's copy."""
    got = memo.get(id(node))
    if got is not None:
        return got
    new = node.copy()
    stack = [(node, new)]
    while stack:
        a, b = stack.pop()
        memo[id(a)] = b
        stack.extend(zip(a.children, b.children, strict=True))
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


_NODES_FIRST = "palladion: nodes copied"  # a memo key no id can equal


def copy_handle(handle, memo: dict):
    if _NODES_FIRST not in memo:
        memo[_NODES_FIRST] = True
        _copy_top_nodes(handle, memo)
    got = memo.get(id(handle))
    if got is not None:
        return got
    new = copy.copy(handle)
    memo[id(handle)] = new
    for name, v in list(vars(handle).items()):
        if name == "_taken_by":  # a copy is a new handle the timeline has not taken
            new.__dict__.pop(name, None)
            continue
        new.__dict__[name] = _copy_value(v, memo)
    return new


def _copy_top_nodes(handle, memo: dict) -> None:
    """Copies, before any handle, the largest subtrees the family's nodes form (an owner's
    node with its members'), so a member reached as a handle of its own, before or after
    its owner, finds its node inside the owner's copy rather than a second, detached one."""
    from .membership import reachable

    nodes = [h.node for h in reachable([handle]) if getattr(h, "node", None) is not None]
    ids = {id(n) for n in nodes}
    for n in nodes:
        a = n.parent
        while a is not None and id(a) not in ids:
            a = a.parent
        if a is None:
            copy_node(n, memo)


__all__ = ["copy_node", "copy_handle"]
