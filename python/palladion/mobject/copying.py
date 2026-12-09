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
        if name not in _LINKS:
            got = _copy_resource(v)
            if got is not v:
                setattr(new, name, got)
    new.__dict__.pop("_palladion_owner", None)  # the copy's owner, if any, registers itself
    new.children = []
    for c in node.children:
        child = copy_node(c, memo)
        child.parent = new
        new.children.append(child)
    return new


_LINKS = frozenset({"parent", "children", "_props", "_clips", "_palladion_owner"})  # set apart in copy_node


def _copy_resource(v):
    """`v` with each array inside it copied (a mesh is a tuple of arrays), at any depth of
    tuples, lists and dicts; `v` itself when it holds none (expressions, numbers and
    strings are values, and stay shared)."""
    if isinstance(v, np.ndarray):
        return v.copy()
    if isinstance(v, (tuple, list)):
        items = [_copy_resource(x) for x in v]
        if all(a is b for a, b in zip(items, v, strict=True)):
            return v
        return tuple(items) if isinstance(v, tuple) else items
    if isinstance(v, dict):
        items = {k: _copy_resource(x) for k, x in v.items()}
        return v if all(items[k] is x for k, x in v.items()) else items
    return v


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
    new = object.__new__(type(handle))  # no pickle restoration: it would link the original's members to it
    memo[id(handle)] = new
    for name, v in list(vars(handle).items()):
        if name == "_members_view":  # the copy makes its own when read
            continue
        if name == "_held_handles":  # keyed by node: the copies' nodes
            pairs = [(_copy_value(n, memo), _copy_value(h, memo)) for n, h in v.values()]
            new.__dict__[name] = {id(n): (n, h) for n, h in pairs}
            continue
        new.__dict__[name] = {} if name == "_parents" else _copy_value(v, memo)
    for m in new.__dict__.get("_submobjects", ()):
        m._parents[id(new)] = weakref.ref(new)
    if new.node is not None and new._owns_members():
        from .membership import register_owner

        register_owner(new)
    new._copied()
    return new


def copy_placed(handle, memo: dict | None = None):
    """`handle.copy()`, `handle.deepcopy()` and `copy.deepcopy(handle)`: a copy of the
    family that sits where the original is drawn. A copied handle whose owner is not
    copied leaves that owner, so the owners' mapping above it is baked into its own
    state (points, or its node's transform); a copied owner keeps its members, which it
    still maps. `memo` is `copy.deepcopy`'s, shared across one deep copy."""
    from .frame import affine_vector
    from .membership import held, owner_of, scene_affine
    from .values import point

    memo = {} if memo is None else memo
    before = set(memo)
    new = copy_handle(handle, memo)
    for orig in [h for h in _handles(handle) if h.node is not None]:
        o = owner_of(orig)
        if id(orig) in before:
            # Copied earlier in this deep copy and baked as detached; now that its owner is
            # copied too, it is mapped back into the owner's frame.
            baked = memo.pop(("placed", id(orig)), None)
            if baked is not None and o is not None and id(o) in memo:
                A, b = baked
                Ai = np.linalg.inv(A)
                _bake(orig, memo, Ai, point(affine_vector(Ai, [-c for c in b], np.zeros(3))), held)
            continue
        if o is None or id(o) in memo:
            continue
        got = scene_affine(orig)
        if got is None:  # its owner is the frame `points_in` reads in: its coordinates are already that frame's
            continue
        A, b = got
        _bake(orig, memo, A, point(b), held)
        memo[("placed", id(orig))] = (A, b)
    return new


def _handles(handle) -> list:
    from .membership import reachable

    return reachable([handle])


def _bake(orig, memo: dict, A: np.ndarray, b, held) -> None:
    new = memo[id(orig)]
    if new._carries():
        try:
            new._affine_own(lambda points: points @ A.T, A, np.zeros(3))
        except TypeError as e:
            if "shear" not in str(e):
                raise
            raise TypeError(f"{type(orig).__name__}.copy(): the composed transform of the owners above it and its "
                            "own node has a shear, which a node's transform cannot hold: copy the outer owner "
                            "instead") from e
        new._shift_own(b)
    elif new._owns_members():  # a grouping owner holds no transform: its members take the mapping
        for h in held(orig):
            _bake(h, memo, A, b, held)


__all__ = ["copy_node", "copy_handle", "copy_placed"]
