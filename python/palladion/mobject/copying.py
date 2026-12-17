"""`copy()` (C3 AD2, the `copy` family): a new node with the same values and its own identity.

A copy of a handle is a new handle whose node, and each node of its family, is a new
core node with the same properties and resources, unkeyed (a key names one node, and
the original keeps it) and with no clips (the timeline acts on nodes it names). A
handle met twice in one family is copied once, so the copy shares as the original
does. Expressions are values and are shared.
"""

from __future__ import annotations

import weakref

import numpy as np

from palladion.core import Node

from . import stepping as _stepping
from .stepping import CALL

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


def copy_node(node: Node, memo: dict) -> Node:
    """The core's copy of `node` (`Node.copy()`: detached, unkeyed, no clips, its children
    copied in order), each node of it recorded in `memo` against its original, so a
    handle met again in the family (an owner's member) finds its node's copy."""
    got = memo.get(id(node))
    if got is not None:
        return got
    new = node.copy()
    memo[id(node)] = new
    new.__dict__.pop("_palladion_owner", None)  # the copy's owner, if any, registers itself
    stack = list(zip(node.children, new.children, strict=True))
    while stack:
        a, b = stack.pop()
        got = memo.get(id(a))
        if got is not None:  # copied before (a member first, in one deep copy): that copy goes here
            b.parent.children[b.parent.children.index(b)] = got
            got.parent = b.parent
            continue
        memo[id(a)] = b
        b.__dict__.pop("_palladion_owner", None)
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


class ShadowMemo(dict):
    """A play-form scene's persistent copies, not an author's independent snapshot."""


def copy_handle(handle, memo: dict):
    if _IN_CALL and (call := CALL.get()) is not None:  # a baked call or a Do, whatever route reached the copy
        call.refuse_copy(handle)
    if _NODES_FIRST not in memo:
        memo[_NODES_FIRST] = True
        _copy_top_nodes(handle, memo)
    got = memo.get(id(handle))
    if got is not None:
        return got
    new = object.__new__(type(handle))  # no pickle restoration: it would link the original's members to it
    memo[id(handle)] = new
    new.__dict__["_parents"] = {}  # first: a copy reached again through its own values links to it
    fields = vars(handle)
    if isinstance(memo, ShadowMemo):
        # A play updates geometry on the shadow. Saves and target edits happen
        # on the original, even after first touch. Don't freeze those slots or
        # enrol their off-screen objects in the scene's shadow memo.
        new.__dict__["_pose_source"] = (weakref.ref(handle), weakref.ref(memo))
        fields = {k: v for k, v in fields.items() if k not in ("target", "saved_state")}
    elif "_pose_source" in fields:
        # Copy out each member's current pose slots with the same deep-copy
        # memo as the geometry, preserving sharing within the new family.
        fields = fields.copy()
        real, shadows = fields.pop("_pose_source")
        source, played = real(), shadows()
        if source is not None and played is not None:
            for slot in ("target", "saved_state"):
                pose = getattr(source, slot)
                # The pose itself may have played, even as a sibling of the
                # copied member. Use its shadow as the shared copy's key too.
                fields[slot] = played.get(id(pose), pose)
    for name, v in list(fields.items()):
        if name == "_members_view":  # the copy makes its own when read
            continue
        if name in ("_taken_by", "_read_only", "_named", "_edits"):  # a copy is a new handle: not taken, named
            # by no item, and the author's to write
            new.__dict__.pop(name, None)
            continue
        if name == "_held_handles":  # keyed by node: the copies' nodes
            pairs = [(_copy_value(n, memo), _copy_value(h, memo)) for n, h in v.values()]
            new.__dict__[name] = {id(n): (n, h) for n, h in pairs}
            continue
        if name in ("_made_at", "_site"):  # the line that made a handle with no node: the copy's own
            from palladion.expr import call_site

            new.__dict__[name] = call_site()
            continue
        if name != "_parents":
            new.__dict__[name] = _copy_value(v, memo)
    from .typeset import Typeset

    c = handle.__dict__.get("_correction") if isinstance(handle, Typeset) else None
    if c is not None:  # a typeset's centring is marked by the translation its node stores (identity): the copy's
        from .frame import authored  # node stores its own, so the mark follows it when it was current

        current = c[1] is authored(handle.node, "translation")
        new.__dict__["_correction"] = (_copy_value(c[0], memo), authored(new.node, "translation")) if current else None
    for m in new.__dict__.get("_submobjects", ()):
        m._parents[id(new)] = weakref.ref(new)
    if new.node is not None and new._owns_members():
        from .membership import register_owner

        register_owner(new)
    new._copied()
    return new


def _copy_top_nodes(handle, memo: dict) -> None:
    """Copies, before any handle, the largest subtrees the family's nodes form (an owner's
    node with its members'), so a member reached as a handle of its own, before or after
    its owner, finds its node inside the owner's copy rather than a second, detached one."""
    nodes = [h.node for h in _handles(handle) if getattr(h, "node", None) is not None]
    ids = {id(n) for n in nodes}
    for n in nodes:
        a = n.parent
        while a is not None and id(a) not in ids:
            a = a.parent
        if a is None:
            copy_node(n, memo)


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
            # Copied earlier in this deep copy and baked as detached; once its owner is
            # copied too, it is mapped back into the owner's frame. Until then the record
            # stays, for the visit that copies the owner.
            if o is None or id(o) not in memo:
                continue
            baked = memo.pop(("placed", id(orig)), None)
            if baked is not None:
                A, b = baked
                Ai = np.linalg.inv(A)
                _bake(orig, memo, Ai, point(affine_vector(Ai, [-c for c in b], np.zeros(3))), held)
            continue
        if o is None or id(o) in memo:
            continue
        A, b = scene_affine(orig)
        _bake(orig, memo, A, point(b), held)
        memo[("placed", id(orig))] = (A, b)
    return new


def _handles(handle) -> list:
    """The handles a copy of `handle` copies: its family's, then each one's companions
    (`Mobject._copy_companions`, copied through its attributes) with their families, and
    theirs in turn, each once. A companion's owners are not copied, so it is baked as a
    member of the family is."""
    from .membership import reachable

    out = reachable([handle])
    seen = {id(h) for h in out}
    i = 0
    while i < len(out):
        for c in out[i]._copy_companions():
            if id(c) in seen:  # reached already, with its family (a typeset every glyph names)
                continue
            new = [h for h in reachable([c]) if id(h) not in seen]
            seen.update(id(h) for h in new)
            out.extend(new)
        i += 1
    return out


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
