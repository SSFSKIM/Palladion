"""`copy()` (C3 AD2, the `copy` family): a new node with the same values and its own identity.

A copy of a handle is a new handle whose node, and each node of its family, is a new
core node with the same properties and resources, unkeyed (a key names one node, and
the original keeps it) and with no clips (the timeline acts on nodes it names). A
handle met twice in one family is copied once, so the copy shares as the original
does. Expressions are shared except for reads within a copied family, which follow
the corresponding copies.
"""

from __future__ import annotations

import contextlib
import weakref
from dataclasses import replace

import numpy as np

from palladion.core import Node, PaintUse

from . import stepping as _stepping
from .stepping import CALL
from .handle import Mobject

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
            memo[id(b)], memo["dropped", id(b)] = got, b  # what the copy names is that one too (`_name`)
            continue
        memo[id(a)] = b
        b.__dict__.pop("_palladion_owner", None)
        stack.extend(zip(a.children, b.children, strict=True))
    return new


def _copy_value(v, memo: dict):
    if isinstance(v, Mobject):
        return _copy_handle(v, memo)
    if isinstance(v, Node):
        return copy_node(v, memo)
    if isinstance(v, np.ndarray):
        result = v.copy()
        if v.dtype == object:
            for i, x in enumerate(v.flat):
                result.flat[i] = _copy_value(x, memo)
        return result
    if isinstance(v, list):
        return [_copy_value(x, memo) for x in v]
    if isinstance(v, tuple):
        values = tuple(_copy_value(x, memo) for x in v)
        if all(a is b for a, b in zip(values, v, strict=True)):
            return v
        return type(v)(*values) if hasattr(v, "_fields") else values
    if isinstance(v, dict):
        return {k: _copy_value(x, memo) for k, x in v.items()}
    return v


SHADOW = [0]  # > 0 while a copy is made that nothing draws, to be read and thrown away: a copy no author has


@contextlib.contextmanager
def shadowing():
    SHADOW[0] += 1
    try:
        yield
    finally:
        SHADOW[0] -= 1


def copy_handle(handle, memo: dict):
    _prepare(handle, memo)
    new = _copy_handle(handle, memo)
    _name(memo)
    return new


def _name(memo: dict) -> None:
    """The copied nodes that name others (a shadow its object, a path its paint, a lit shape its lamps) name the copies of
    those."""
    for n in list(memo.values()):
        if isinstance(n, Node):
            if (lit := n.__dict__.get("lit")) is not None:
                n.lit = lit.under(memo)
            for name in n.NAMES:
                use = getattr(n, name)
                at = use.node if isinstance(use, PaintUse) else use
                if at is not None and (new := memo.get(id(at))) is not None and new is not at:
                    setattr(n, name, replace(use, node=new) if isinstance(use, PaintUse) else new)
            if n.order_by:
                n.order_by = tuple((memo.get(id(o), o), behind) for o, behind in n.order_by)


def _prepare(handle, memo: dict, family=None):
    """For each new root, establish shared declarations and nodes before attributes."""
    if _IN_CALL and (call := CALL.get()) is not None:  # a baked call or a Do, whatever route reached the copy
        call.refuse_copy(handle)
    if family is None:
        family = _handles(handle)
    for h in family:
        if (keep := getattr(h, "keep_room", None)) is not None:
            keep()  # the room of an item that changes, as its copy is laid out in it
    if memo:
        _share_declarations(family, memo)
    _copy_top_nodes(family, memo)
    return family


def _copy_handle(handle, memo: dict):
    got = memo.get(id(handle))
    if got is not None:
        return got
    new = object.__new__(type(handle))  # no pickle restoration: it would link the original's members to it
    memo[id(handle)] = new
    new.__dict__["_parents"] = {}  # first: a copy reached again through its own values links to it
    for name, v in list(vars(handle).items()):
        if name in ("_members_view", "_slot_owner", "_cut_view"):  # no cached views or external slot links
            continue
        if name == "_fill_said":  # by the timeline's statements of the original (`animate.fills`)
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
    if new.__dict__.get("_updaters"):
        from palladion.animation.updaters import link

        new.__dict__["_updaters_copied"] = True
        link(new)
    for m in new.__dict__.get("_submobjects", ()):
        m._parents[id(new)] = weakref.ref(new)
    if new.node is not None and handle.node is not new.node:
        from palladion.paint.node import copied

        copied(handle.node, new.node, memo, SHADOW[0] > 0)
    if new.node is not None and new._owns_members():
        from .membership import register_owner

        register_owner(new)
    new._copied()
    return new


def _copy_top_nodes(family, memo: dict) -> None:
    """Copies, before any handle, the largest subtrees the family's nodes form (an owner's
    node with its members'), so a member reached as a handle of its own, before or after
    its owner, finds its node inside the owner's copy rather than a second, detached one."""
    nodes = [h.node for h in family if getattr(h, "node", None) is not None]
    ids = {id(n) for n in nodes}
    for n in nodes:
        a = n.parent
        while a is not None and id(a) not in ids:
            a = a.parent
        if a is None:
            copy_node(n, memo)


def copy_placed(handle, memo: dict | None = None, *, family=None):
    """`handle.copy()`, `handle.deepcopy()` and `copy.deepcopy(handle)`: a copy of the
    family that sits where the original is drawn. A copied handle whose owner is not
    copied leaves that owner, so the owners' mapping above it is baked into its own
    state (points, or its node's transform); a copied owner keeps its members, which it
    still maps. `memo` is `copy.deepcopy`'s, shared across one deep copy."""
    from .frame import affine_vector
    from .membership import held, owner_of, scene_affine, scene_edits, undone
    from .owner import LayoutOwner
    from .layer import line_scale, widen
    from .slots import copy_slot, shifted
    from .typeset import Typeset
    from .values import fold, is_expr

    memo = {} if memo is None else memo
    family = _handles(handle) if family is None else family
    for h in family:  # an item's own transform is its offset from its slot, whatever a read of it centred before
        if isinstance(h, Typeset) and h._in_container():
            h._uncentre()
    family = _prepare(handle, memo, family)
    before = {id(h) for h in family if id(h) in memo}
    new = _copy_handle(handle, memo)
    for orig in family:
        if orig.node is None:
            continue
        o = owner_of(orig)
        if id(orig) in before:
            # Copied earlier in this deep copy and baked as detached; once its owner is
            # copied too, it is mapped back into the owner's frame. Until then the record
            # stays, for the visit that copies the owner.
            if o is None or id(o) not in memo:
                continue
            baked = memo.pop(("placed", id(orig)), None)
            if baked is not None:
                item, back = isinstance(o, LayoutOwner), memo[id(orig)]
                if item and isinstance(orig, Typeset) and "_correction" not in orig.__dict__:
                    back.__dict__.pop("_correction", None)
                back_by = undone(baked)
                _bake(orig, memo, back_by, held)
                if is_expr(wider := line_scale(o)) or wider != 1:
                    widen(back, fold(1 / wider), [L for L, _ in back_by])
                if item:  # an item again, in the copy of its container
                    copy_slot(back, orig, shifted(orig))
            continue
        if o is None or id(o) in memo or id(orig) not in memo:  # not in it: a part of what a Transform replaced
            continue
        edits = scene_edits(orig)
        item, new_item = isinstance(o, LayoutOwner), memo[id(orig)]
        if item and isinstance(orig, Typeset):
            new_item._leave_container(orig)
        _bake(orig, memo, edits, held)
        if is_expr(wider := line_scale(o)) or wider != 1:
            widen(new_item, wider, [L for L, _ in edits])
        if item:  # a container the copy joins places it anew
            copy_slot(new_item, None, affine_vector(scene_affine(orig)[0], shifted(orig), np.zeros(3)))
        memo[("placed", id(orig))] = edits
    _name(memo)
    return new


def own_values(handle, memo: dict, own: bool) -> None:
    """Before `handle` is copied: the values that belong to it or to a part of it are copied with it, or (`own` False) are
    the copy's as they are the original's."""
    family = _handles(handle)
    values = [t for h in family for t in h.trackers]
    if not values:
        return
    if not own:
        for t in values:
            memo.setdefault(id(t), t)
            memo.setdefault(id(t.node), t.node)
        return
    from palladion.animation.updaters import refuse_held

    refuse_held(handle, family, values)


def _alias(real, new, memo: dict):
    memo[id(real)] = new
    if real.node is not None and new.node is not None:
        memo[id(real.node)] = new.node


def _share_declarations(family, memo: dict):
    """A selection can declare an equation after its copy was made. Extend that
    same copy (a shadow for a later play, or an author's deepcopy) with its own
    declaration, matching by typesetter index, not by display or selection order."""
    from .typeset import Typeset

    for real in family:
        if id(real) not in memo or not isinstance(real, Typeset):
            continue
        glyphs = real.__dict__.get("_glyphs")
        if not glyphs or all(id(g) in memo for g in glyphs):
            continue
        new = memo[id(real)]
        if type(real) is not type(new) or real.node.source != new.node.source:
            continue  # a morph's box may be read from its target, but their glyphs don't correspond
        new._resolve_for_view()
        for glyph, copied in zip(glyphs, new._glyphs, strict=True):
            _alias(glyph, copied, memo)


def copy_at_poses(handle, family, poses: dict, memo: dict, line: int):
    """Copy the played parts of a graph first, then assemble the rest around them.
    Both names of a placed object (the authored handle and its shadow) designate
    one copy, including its node. No copy ever imports the shadow itself. `line` is
    where the plays stand in the order the script made things."""
    from .animate import fills
    from .slots import copied_at_pose

    for real in family:
        shadow = poses.get(id(real))
        if shadow is None or memo.get(id(real)) is real:  # shared with the copy (`own_values`)
            continue
        if id(shadow) not in memo:
            copy_placed(shadow, memo)
            copied_at_pose(memo[id(shadow)], real, shadow)
        new = memo[id(shadow)]
        # A member played via a collection may already be in scene coordinates
        # in the shadow graph. Rejoining its real owner must undo that bake too.
        placed = ("placed", id(real))
        if id(real) not in memo and placed in poses:
            memo[placed] = poses[placed]
        _alias(real, new, memo)
        new._unfilled = not fills(real, line)

    new = copy_placed(handle, memo, family=family)
    for real in () if SHADOW[0] else family:
        if (late := getattr(real, "_copied_late", None)) is not None and id(real) in poses:
            late(memo[id(real)], memo)
    return new


def rebind_reads(memo: dict) -> None:
    """Close an author's copy over its own drawing, once all aliases are known.

    A read names both a physical node and, for a live box, the role that a
    Transform follows. Rebind both, including reads in geometry the handle
    may lower again. A reference outside the copy remains live. Revisit
    earlier copies in the same deepcopy: a follower can precede its leader.
    Internal shadows and compiler copies are not new authoring graphs.
    """
    from dataclasses import replace

    from palladion import expr as X
    from palladion.core.nodes import ReadTarget
    from palladion.expr.containers import expressions, mapped

    from .animate import RoleBox
    from .collection import projection
    from .handle import Mobject
    from .membership import members_now

    roles, proved = {}, set()

    def role_of(h):
        if id(h) in memo:
            return memo[id(h)]
        if h.node is not None:
            return h
        # A temporary selection (Group(a, b).live) is not itself a
        # member of the copy. Its reduction still follows the copied roles.
        if id(h) not in roles:
            old = members_now(h)
            now = [role_of(m) for m in old]
            roles[id(h)] = projection(h, now) if any(a is not b for a, b in zip(old, now)) else h
        return roles[id(h)]

    def leaf(e):
        if e.op != X.Op.Read or not isinstance(e.owner, ReadTarget):
            return None
        r = e.owner
        node = memo.get(id(r.node), r.node)
        frame = memo.get(id(r.frame), r.frame)
        if r.channel == "world" and node is not r.node and id(node) not in proved:
            from .constant_points import copy_world_reads

            copy_world_reads(r.node, node, memo)
            proved.add(id(node))
        if isinstance(r, RoleBox):
            role = role_of(r.group)
            if role is not r.group:
                return X.read(replace(r, node=node, frame=frame, role=role, epoch=len(vars(role).get("_stood", ()))))
        if node is not r.node or frame is not r.frame:
            return X.read(replace(r, node=node, frame=frame))
        return None

    seen, roots, fields = set(), [], []
    for k, obj in memo.items():
        if not isinstance(obj, (Mobject, Node)) or id(obj) in seen or k == id(obj):
            continue
        seen.add(id(obj))
        for name, value in vars(obj).items():
            if name.startswith("_") and name not in ("_props", "_pts", "_style", "_background", "_correction",
                                                                    "_alias", "_alias_closed", "_hands"):
                continue
            before = len(roots)
            expressions(value, roots)
            if len(roots) != before:
                fields.append((obj, name, value))
    if roots:
        changes = {id(e): r for e, r in zip(roots, X.replace_leaves(roots, leaf), strict=True) if r is not e}
        if changes:
            # The typeset correction and the translation it marks share one tuple.
            containers = {}
            for obj, name, value in fields:
                vars(obj)[name] = mapped(value, changes, containers)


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


def _bake(orig, memo: dict, edits: list, held) -> None:
    from .slots import note_shift
    from .values import point

    new = memo[id(orig)]
    if new._carries():
        try:
            for A, b in edits:
                new._affine_own(lambda points, A=A: points @ A.T, A, np.zeros(3))
                new._shift_own(point(b))
        except TypeError as e:
            if "shear" not in str(e):
                raise
            raise TypeError(f"{type(orig).__name__}.copy(): the composed transform of the owners above it and its "
                            "own node has a shear, which a node's transform cannot hold: copy the outer owner "
                            "instead") from e
        note_shift(new)
    elif new._owns_members():  # a grouping owner holds no transform: its members take the mapping
        for h in held(orig):
            _bake(h, memo, edits, held)


__all__ = ["copy_node", "copy_handle", "copy_placed"]
