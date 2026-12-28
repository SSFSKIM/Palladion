"""`copy()` (C3 AD2, the `copy` family): a new node with the same values and its own identity.

A copy of a handle is a new handle whose node, and each node of its family, is a new
core node with the same properties and resources, unkeyed (a key names one node, and
the original keeps it) and with no clips (the timeline acts on nodes it names). A
handle met twice in one family is copied once, so the copy shares as the original
does. Expressions are shared except for reads within a copied family, which follow
the corresponding copies; and the functions that update it, or that it keeps, name in the
copy an author makes what was copied with it (`animation.captured`).
"""

from __future__ import annotations

import contextlib
import copy
import dis
import functools
import types
import weakref
from dataclasses import replace

import numpy as np

from palladion.core import Node, PaintUse, bakes
from palladion.expr import Expr

from . import cuts
from . import stepping as _stepping
from .stepping import CALL
from .handle import Mobject, is_view
from .named_order import HELD, said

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
    _unowned(new)
    cuts.node_copied(new)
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
        _unowned(b)
        cuts.node_copied(b)
        stack.extend(zip(a.children, b.children, strict=True))
    return new


class Named:
    """A thing that an object names and doesn't hold, a table that a scarf lies on: a copy of the object names the copy of it where that was copied too, and else the same one."""

    __slots__ = ("it",)

    def __init__(self, it):
        self.it = it


_PLAIN = frozenset((float, int, str, bool, type(None), Expr))  # what a copy shares, told by its type alone


def _unowned(node: Node) -> None:
    """A copy's owner, if any, registers itself, and no hand has it that has the original."""
    node.__dict__.pop("_palladion_owner", None)
    if not SHADOW[0]:
        node.__dict__.pop("_worn", None)
    if not SHADOW[0] and (of := node.__dict__.pop("_lent", None)) is not None:
        of.lets(node)


def _copy_value(v, memo: dict):
    if type(v) in _PLAIN:
        return v
    if isinstance(v, Named):
        return Named(_copy_handle(v.it, memo)) if id(v.it) in memo or id(v.it) in memo.get(_FAMILY, ()) else v
    if isinstance(v, Mobject):
        return v if id(v) in memo.get(_SHARED, ()) and id(v) not in memo else _copy_handle(v, memo)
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
        if _PLAIN.issuperset(map(type, v)):
            return v
        values = tuple([_copy_value(x, memo) for x in v])
        if all([a is b for a, b in zip(values, v, strict=True)]):
            return v
        return type(v)(*values) if hasattr(v, "_fields") else values
    if isinstance(v, dict):
        return {k: _copy_value(x, memo) for k, x in v.items()}
    if type(v) in (set, frozenset):
        return type(v)(_copy_value(x, memo) for x in v)
    if getattr(type(v), "_WITH_ITS_HANDLE", False) or _authors(type(v)) and not SHADOW[0]:  # an object of the author's own that a figure keeps goes with it, as in Manim
        new = memo.get(id(v))
        if new is None:
            new = memo[id(v)] = copy.copy(v)
            vars(new).update({k: _copy_value(x, memo) for k, x in vars(v).items()})
        return new
    return v


@functools.lru_cache(maxsize=None)
def _authors(cls) -> bool:
    """Whether `cls` is a plain class of the author's, one that has nothing of a library's or of Python's in it."""
    from palladion.animation.updaters import _author_class

    return cls is types.SimpleNamespace or cls is not object and cls.__dictoffset__ != 0 and all(
        c is object or c.__module__ in ("typing", "abc") or _author_class(c) for c in cls.__mro__)


# In a copy's memo: the ids of what is copied, what the copies share (`_note_shared`), by id, the script state at the line of
# an author's copy, or None (`plain_reads.deepcopy_at_line`), and what was said of several nodes at once (`once`), by id.
_FAMILY, _SHARED, LINE, _SAID = "family", "shared", "line", "said"


@functools.lru_cache(maxsize=None)
def _written(cls) -> tuple | None:
    """Of a class of figures that the author wrote: where its code stands, as (file, first line, last line) of each function,
    and the attributes that the SDK's own classes under it set. None of any other class."""
    from palladion.animation.updaters import _author_class

    if not any(map(_author_class, cls.__mro__)):
        return None
    lines, theirs = [], set()
    for c in cls.__mro__:
        for f in vars(c).values():
            f = getattr(f, "fget", None) or getattr(f, "func", None) or getattr(f, "__func__", None) or f
            if not isinstance(f, types.FunctionType):
                continue
            if _author_class(c):
                at = [n for code in _codes(f.__code__) for *_, n in code.co_lines() if n is not None]
                lines.append((f.__code__.co_filename, min(at), max(at)))
            else:
                theirs |= {i.argval for i in dis.get_instructions(f.__code__) if i.opname == "STORE_ATTR"}
    return lines, theirs


def _codes(code) -> list:
    return [code, *(c for x in code.co_consts if isinstance(x, types.CodeType) for c in _codes(x))]


def _kept(handle) -> tuple[list, list]:
    """What a figure of the author's class keeps in its attributes: what was made in its class's code, and the rest, with
    what any handle only follows (`Mobject._FOLLOWS`)."""
    own, others = [], [getattr(handle, name) for name in type(handle)._FOLLOWS]
    written = _written(type(handle))
    if written is None:
        return own, others
    lines, theirs = written

    def walk(v):
        if isinstance(v, Mobject):
            file, line = (v.node.site if v.node is not None else v.__dict__.get("_made_at", ("", 0)))[:2]
            inside = "_made_inside" in v.__dict__ or any(file == f and first <= line <= last for f, first, last in lines)
            (own if inside else others).append(v)
        elif isinstance(v, (list, tuple, set, frozenset)):
            for x in v:
                walk(x)
        elif isinstance(v, dict):
            for x in v.values():
                walk(x)
        elif _authors(type(v)):
            for x in vars(v).values():
                walk(x)

    for name, v in vars(handle).items():
        if name[:1] != "_" and name not in theirs:
            walk(v)
    return own, others


def _note_shared(handle, memo: dict) -> None:
    """What a figure of the author's class keeps as an attribute, and neither holds nor made in its class's code, is not its
    own: a clock of the whole scene, the thing it looks at; nor are the rows that copies stand by. Its copies keep that same
    one."""
    own, others = _kept(handle)
    family, shared = memo.get(_FAMILY, ()), memo.setdefault(_SHARED, {})
    for v in others:
        if id(v) in family:
            own.append(v)
        else:
            shared[id(v)] = v
    for v in own:
        v.__dict__["_made_inside"] = True  # its copy's line is the copy's


# By copy in progress, what has more to do once all of it is there (`_complete_copy`: numbers that follow a value, then the
# lines that hold them); None where the copy is not an author's.
LATER: list = []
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
    memo[_SAID] = {}
    for n in list(memo.values()):
        if isinstance(n, Node):
            for told in ("lit", "edged", "stood", "hung", "shows"):
                if (about := n.__dict__.get(told)) is not None:
                    setattr(n, told, once(about, memo))
            if (lamp := n.__dict__.get("_palladion_lamp")) is not None:
                n._palladion_lamp = new = memo.get(id(lamp), lamp)
                if new is not lamp:
                    new._lights_copies(memo)
            if (worn := n.__dict__.get("shader")) is not None and worn.lamps and not SHADOW[0]:  # its lamps that were copied with it
                had = {id(a): b for a, b in n.__dict__.get("_palladion_lamps", ())}
                now = [(a, had.get(id(a), a)) for a in worn.lamps]
                n._palladion_lamps = tuple((a, memo.get(id(b), b)) for a, b in now)
            if (laid := n.__dict__.get("laid_as")) is not None:
                n.laid_as = laid.under(memo, n, SHADOW[0] > 0)
            for simulated in ("cloth", "smoke", "liquid", "piece"):
                if (about := n.__dict__.get(simulated)) is not None:
                    setattr(n, simulated, bakes.among(about, memo))
            for name in n.NAMES:
                use = getattr(n, name)
                if isinstance(use, tuple):
                    if any(isinstance(m, Node) and id(m) in memo for m in use):
                        setattr(n, name, tuple(memo.get(id(m), m) if isinstance(m, Node) else m for m in use))
                    continue
                at = use.node if isinstance(use, PaintUse) else use
                if at is not None and (new := memo.get(id(at))) is not None and new is not at:
                    setattr(n, name, replace(use, node=new) if isinstance(use, PaintUse) else new)
            if n.order_by:
                n.order_by = tuple((memo.get(id(o), o), behind) for o, behind in n.order_by)
            if not SHADOW[0] and (named := said(n)) is not None:
                setattr(n, HELD, named.in_copy(memo))
            if (course := n.__dict__.get("course")) is not None:
                course.copied(n, memo)
    del memo[_SAID]
    cuts.copied(memo, SHADOW[0] > 0)


def once(about, memo: dict):
    """What was said of some nodes on the copy, one for all that share it."""
    if (made := memo[_SAID].get(id(about))) is None:
        made = memo[_SAID][id(about)] = about, about.under(memo)
    return made[1]


def _prepare(handle, memo: dict, family=None):
    """For each new root, establish shared declarations and nodes before attributes."""
    if _IN_CALL and (call := CALL.get()) is not None:  # a baked call or a Do, whatever route reached the copy
        call.refuse_copy(handle)
    if family is None:
        family = _handles(handle)
    for h in family:
        if (keep := getattr(h, "keep_room", None)) is not None:
            keep()  # the room of an item that changes, as its copy is laid out in it
        if (outlined := getattr(h, "_outlined", None)) is not None:
            outlined()  # what a figure bends: its copy shares the outlines
        elif (worked := getattr(type(getattr(h, "node", None)), "_worked", None)) is not None:
            worked(h.node)  # and so does the copy of a part of it
    if memo:
        _share_declarations(family, memo)
    memo[_FAMILY] = {id(x) for h in family for x in (h, *h.trackers)}
    _copy_top_nodes(family, memo)
    return family


def _copy_handle(handle, memo: dict):
    got = memo.get(id(handle))
    if got is not None:
        return got
    if not SHADOW[0] and (frozen := getattr(handle, "_frozen", None)) is not None:  # what follows a formula is copied as it stands
        new = memo[id(handle)] = frozen()
        return new
    new = object.__new__(type(handle))  # no pickle restoration: it would link the original's members to it
    memo[id(handle)] = new
    _note_shared(handle, memo)
    new.__dict__["_parents"] = {}  # first: a copy reached again through its own values links to it
    for name, v in list(vars(handle).items()):
        if name in ("_members_view", "_cut_view", "_bent_in"):  # no cached views or external links
            continue
        if name == "_lent" and not SHADOW[0]:  # by a hand (`rig.holding`), which has the original
            continue
        if name == "_fill_said":  # by the timeline's statements of the original (`animate.fills`)
            continue
        if name in ("_taken_by", "_named", "_edits", "_points_taken"):  # a copy is a new handle: not taken, named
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
    from palladion.mobject.typeset import Typeset

    c = handle.__dict__.get("_correction") if isinstance(handle, Typeset) else None
    if c is not None:  # a typeset's centring is marked by the translation its node stores (identity): the copy's
        from palladion.mobject.frame import authored  # node stores its own, so the mark follows it when it was current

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
    if new.node is not None and (new._owns_members() or new.__dict__.get("_cut_along")):
        from palladion.mobject.membership import register_owner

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
    from palladion.mobject.frame import affine_vector
    from palladion.mobject.membership import HELD, held, in_hand, owner_of, scene_affine, scene_edits, undone
    from palladion.mobject.owner import LayoutOwner
    from palladion.mobject.layer import line_scale, widen
    from palladion.mobject.slots import copy_slot, shifted
    from palladion.mobject.turn_to import detached
    from palladion.mobject.typeset import Typeset
    from palladion.mobject.values import fold, is_expr

    memo = {} if memo is None else memo
    family = _handles(handle) if family is None else family
    for h in family:  # an item's own transform is its offset from its slot, whatever a read of it centred before
        if isinstance(h, Typeset) and h._in_container():
            h._uncentre()
    family = _prepare(handle, memo, family)
    before = {id(h) for h in family if id(h) in memo}
    new = _copy_handle(handle, memo)
    detached(handle, new)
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
        held_by_hand = not SHADOW[0] and in_hand(orig.node) is not None  # it leaves the hand too, where that has it or has put it
        if o is None and not held_by_hand or o is not None and id(o) in memo or id(orig) not in memo:  # not in it: a part of what a Transform replaced
            continue
        edits = scene_edits(orig)
        item, new_item = isinstance(o, LayoutOwner), memo[id(orig)]
        if item and isinstance(orig, Typeset):
            new_item._leave_container(orig)
        _bake(orig, memo, edits, held)
        new_item.node.__dict__.pop("_worn", None)
        if o is not None and (is_expr(wider := line_scale(o)) or wider != 1):
            widen(new_item, wider, [L for L, _ in edits])
        if item:  # a container the copy joins places it anew
            copy_slot(new_item, None, affine_vector(scene_affine(orig)[0], shifted(orig), np.zeros(3)))
        memo[("placed", id(orig))] = edits
    _name(memo)
    if HELD[0] and not SHADOW[0]:
        from palladion.rig.attached import copied

        for orig in family:
            if id(orig) in memo and id(orig) not in before:
                copied(orig, memo)
    return new


def own_values(handle, memo: dict, own: bool) -> list:
    """Before `handle` is copied: the values that belong to it or to a part of it, which are copied with it, or (`own` False)
    are the copy's as they are the original's."""
    family = _handles(handle)
    values = [t for h in family for t in h.trackers]
    values = list({id(t): t for t in (*values, *(h for h in family if h._VALUE and h is not handle))}.values())
    if not own:
        for t in values:
            memo.setdefault(id(t), t)
            memo.setdefault(id(t.node), t.node)
    return values


def _alias(real, new, memo: dict):
    from palladion.paint.node import alike_below, parts_below

    memo[id(real)] = new
    if real.node is not None and new.node is not None:
        memo[id(real.node)] = new.node
        if parts := parts_below(real.node):  # which what goes by its light reads
            alike_below(new.node, real.node)
            memo.update(zip(map(id, parts), parts_below(new.node), strict=True))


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
            continue  # a box may be read from another object's, but their glyphs don't correspond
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

    # A clock, a field or rows that one of them only follows (`_note_shared`), and which a play has moved: the copy follows
    # the thing itself, not what stands for it at this line.
    ours, followed = {id(x) for h in family for x in (h, *h.trackers)}, {}
    for v in (v for real in family for v in _kept(real)[1] if (v._VALUE or v._draws_nothing) and id(v) not in ours):
        shadow = poses.get(id(v))
        if shadow is not None and id(v) not in memo and id(shadow) not in memo:
            followed.update({id(shadow): v, id(shadow.node): v.node})
    memo.update(followed)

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

    made = copy_placed(handle, memo, family=family)
    for real in family:  # the names a line since then gave the real one's parts
        shadow, new = poses.get(id(real)), memo.get(id(real))
        if shadow is None or new is None or new is real:
            continue
        for name, v in vars(real).items():
            if name[0] != "_" and name != "node" and (name not in vars(new) or _holds_objects(v)):
                vars(new)[name] = _copy_value(_as_posed(v, poses), memo)
    for k in followed:  # a copy of them in the same `copy.deepcopy` is one
        del memo[k]
    for real in () if SHADOW[0] else family:
        if (late := getattr(real, "_copied_late", None)) is not None and id(real) in poses:
            late(memo[id(real)], memo)
    return made


def _holds_objects(v) -> bool:
    if isinstance(v, (list, tuple, dict)):
        return any(map(_holds_objects, v.values() if isinstance(v, dict) else v))
    return isinstance(v, Mobject)


def _as_posed(v, poses: dict):
    """`v`, a name's value, with each object in it as it stands at the line."""
    if isinstance(v, Mobject):
        return poses.get(id(v), v)
    if type(v) in (list, tuple):
        return type(v)(_as_posed(x, poses) for x in v)
    return {k: _as_posed(x, poses) for k, x in v.items()} if type(v) is dict else v


def read_in_copy(memo: dict, kept: bool = False):
    """For `expr.replace_leaves`: what stands in the copy for a read of something copied. A read names both a physical node
    and, for a live box, the role that a Transform follows; both are the copy's. `kept`: the copies are of nodes alone, kept off
    stage as a line of the script finds them (`timeline/mapped.py`), whose paths have the points that the originals are proved to have."""
    from dataclasses import replace

    from palladion import expr as X
    from palladion.core.nodes import ReadTarget

    from .animate import RoleBox
    from .collection import projection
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
        if r.channel == "world" and not kept and node is not r.node and id(node) not in proved:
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

    return leaf


def in_copy(value, memo: dict):
    """`value`, an expression or what holds some, as the copy has it."""
    from palladion import expr as X
    from palladion.expr.containers import expressions, mapped

    held = expressions(value, [])
    return mapped(value, {id(e): r for e, r in zip(held, X.replace_leaves(held, read_in_copy(memo)), strict=True) if r is not e})


def plans_in_copy(memo: dict) -> None:
    """Labels are placed by a plan of what they are placed by (`LabelColumn`, `CurveLabels`), which a label's copies share:
    they go on following the same marks. Where the marks are copied too, or a value that moves them, the copy has a plan of
    its own (`plan.in_copy`)."""
    def own(plan):
        if not hasattr(type(plan), "in_copy"):
            return plan
        if id(plan) not in memo:
            memo[id(plan)] = plan.in_copy(memo)
        return memo[id(plan)]

    for h in [h for k, h in memo.items() if isinstance(h, Mobject) and k != id(h)]:
        d = vars(h)
        if "_plan" in d:
            d["_plan"] = own(d["_plan"])
        for name in ("_column_places", "_curve_plan"):
            if name in d:
                d[name] = own(d[name][0]), *d[name][1:]
        if isinstance(settle := d.get("_settle_form"), types.MethodType):
            d["_settle_form"] = types.MethodType(settle.__func__, own(settle.__self__))


def rebind_reads(memo: dict) -> None:
    """Close an author's copy over its own drawing, once all aliases are known.

    Rebind its reads (`read_in_copy`), including those in all that its handles
    keep, from which they answer or lower again. A reference outside the copy
    remains live. Revisit earlier copies in the same deepcopy: a follower can
    precede its leader.
    Internal shadows and compiler copies are not new authoring graphs.
    """
    from palladion import expr as X
    from palladion.core.tables import Copies, Lines, Table, of_copies
    from palladion.expr.containers import PLAIN, expressions, mapped

    leaf = read_in_copy(memo)
    for obj in list(memo.values()):  # copies that lie on what was copied with them lie on its copy
        if isinstance(obj, Copies) and any(id(n) in memo for n in obj.lies_on):
            obj.lies_on = tuple(memo.get(id(n), n) for n in obj.lies_on)
            if id(obj.table) not in memo:
                memo[id(obj.table)] = obj.table.reading(leaf)
            obj.table = memo[id(obj.table)]
    seen, roots, fields = set(), [], []
    for k, obj in memo.items():
        if not (isinstance(obj, (Mobject, Node)) or hasattr(type(obj), "in_copy")) or id(obj) in seen or k == id(obj):
            continue
        seen.add(id(obj))
        if isinstance(obj, Lines):  # what a line runs through is a formula in a table, which a line and its copy share
            obj.table = obj.table.reading(leaf)
        for name in obj._FOLLOWS if isinstance(obj, Mobject) else ():  # copied with it after all, by the same `copy.deepcopy`
            vars(obj)[name] = memo.get(id(vars(obj)[name]), vars(obj)[name])
        for name, value in vars(obj).items():
            if name == "_goes_with":  # the nodes of what it was made about (`in_frame.goes_with`)
                obj.__dict__[name] = tuple(tuple(tuple(memo.get(id(n), n) for n in nodes) for nodes in way) for way in value)
                continue
            if type(value) in PLAIN or name[:1] == "_" and isinstance(obj, Node) and name != "_props":
                continue
            if name == "columns" and isinstance(obj, Table):
                value = tuple(c.formula for c in value)
            before = len(roots)
            expressions(value, roots)
            if len(roots) != before:
                fields.append((obj, name, value))
    if roots:
        now = X.replace_leaves(roots, leaf)
        if X.moments_made:
            from .own_time import of_copies as of_layers

            now = [of_layers(e, memo) if X.holds(e, X.DRAWN) else e for e in now]
        if any(isinstance(n, Table) for n in memo.values()):
            now = of_copies(now, memo)
        changes = {id(e): r for e, r in zip(roots, now, strict=True) if r is not e}
        if changes:
            # The typeset correction and the translation it marks share one tuple.
            containers = {}
            for obj, name, value in fields:
                new = mapped(value, changes, containers)
                vars(obj)[name] = obj.with_formulas(new) if name == "columns" and isinstance(obj, Table) else new


def _handles(handle) -> list:
    """The handles a copy of `handle` copies: its family's, then each one's companions
    (`Mobject._copy_companions`, copied through its attributes, and what a figure of the author's
    class made and keeps) with their families, and theirs in turn, each once. A companion's
    owners are not copied, so it is baked as a member of the family is."""
    from .membership import reachable

    out = reachable([handle])
    seen = {id(h) for h in out}
    i = 0
    while i < len(out):
        for c in (*out[i]._copy_companions(), *(h for h in _kept(out[i])[0] if not is_view(h))):
            if id(c) in seen:  # reached already, with its family (a typeset every glyph names)
                continue
            new = [h for h in reachable([c]) if id(h) not in seen]
            seen.update(id(h) for h in new)
            out.extend(new)
        i += 1
    return out


KEEPS_POINTS = [0]  # over 0: a copy is made of what stands at a line, for an edit there


def _bake(orig, memo: dict, edits: list, held) -> None:
    from .frame import Frame
    from .slots import note_shift
    from .values import point

    new = memo[id(orig)]
    if KEEPS_POINTS[0] and new.__dict__.get("_pts") is not None and new._carries() and not new._has_depth():
        for A, b in edits:  # as a play would: what a line says of it is said over the points it has
            Frame(new.node).edit(A, (0., 0., 0.), None)
            Frame(new.node).edit(None, None, point(b))
        note_shift(new)
    elif new._carries():
        for A, b in edits:
            new._affine_own(lambda points, A=A: points @ A.T, A, np.zeros(3))
            new._shift_own(point(b))
        note_shift(new)
    elif new._owns_members():  # a grouping owner holds no transform: its members take the mapping
        for h in held(orig):
            _bake(h, memo, edits, held)


__all__ = ["copy_node", "copy_handle", "copy_placed"]
