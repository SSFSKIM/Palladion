"""Membership: which node is whose child, settled from the handles (C3 AD2; Z4).

One rule places every node a set of handles reaches, for an owner on its own and for
a scene. It is computed from the handles, never from the parent links an earlier
settlement left, so the result does not depend on the order things were added or
changed in, and it is validated whole before any link changes.

- **Owners.** Every owner the handles reach (through families, owners' members
  included) claims its members' nodes: `family_nodes` of its members, which stops at
  a nested owner, whose members come with its node. Families are live, as Manim's
  are (`Mobject.get_family`), so a collection among an owner's members is read as it
  stands now. A node claimed by several owners goes to the innermost, the one every
  other claimant holds; two claimants neither of which holds the other, or owners
  that hold one another, are refused.
- **The scene's root** claims the family nodes of what the scene was given, in
  Manim's paint order. A node an owner claims is drawn with that owner, which must
  then be on the scene itself; an owner's member is never a root child.
- **What a node is already under.** A node may move from an owner the handles reach,
  or from the root of the scene being settled (an owner on that scene takes it).
  A node under another scene, or under an owner the handles do not reach, is
  refused, naming it: the author removes it there first.

Nothing reads a node's parent to decide this; hooks that do (a typeset node asks
whether a layout places it) run after the settlement. Before any link changes, each
owner whose direct children change is told what enters and leaves it, and from or to
where (`Owner._members_moving`): an owner that keeps its members where they were drawn
converts them then, and may refuse the settlement.

**Every change settles.** A handle knows the handles whose members it is (`_parents`),
so a change of any handle's members settles the owners above it at once (`follow`):
the tree always stands as the rule places it, and a node's parent is its owner. Reads
and edits go through that chain in scene coordinates (`to_scene`): a member's own
points are in its owner's coordinates, and each owner maps its members' through one
method, `Owner._member_groups`.
"""

from __future__ import annotations

import contextlib
import threading
import weakref

import numpy as np

from palladion.core import Node

from . import in_frame

# An owner's node names its owner, so the chain of owners above a handle is its node's
# parents. The link is part of the node and handle graph (a node and its owner hold each
# other): an owner lives exactly as long as something reaches it, a member that is still
# held included, and an unreferenced owner and its subtree are collected together.
_OWNER = "_palladion_owner"
# A node a compile makes in an owner's for what takes the place of a part of it, which stands there where the scene had
# it (`timeline.seats`): what it holds is in the scene's own coordinates, as something no owner holds.
SEAT = "_palladion_seat"
# A node a compile makes above what goes along with something (`timeline.carried`), which is held by what held it before.
CARRIER = "_palladion_carrier"


def everything(handles):
    """`handles` and all that stands in them, each once. Of an equation's part that nobody has looked into yet, it alone: which glyphs it has
    may take the page that the build has still to bind (`tex/external.py`), and nothing else stands there."""
    stack, seen = [*handles][::-1], set()
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        yield m
        if not vars(m).get("_lazy"):
            stack.extend(m._placed_members()[::-1])


def register_owner(owner, node: Node | None = None) -> None:
    setattr(owner.node if node is None else node, _OWNER, owner)


def owner_of(handle):
    """The owner whose node holds `handle`'s node, or None (on the scene's root, or not
    placed). It agrees with `held`: both are the rule `settle` places nodes by."""
    n = handle.node
    if HELD[0] and n is not None and (worn := n.__dict__.get("_worn")) is not None:  # what lay on a part of a figure and is taken from there (`rig.holding.Worn`)
        return worn.worn
    p = None if n is None else n.parent
    while p is not None and hasattr(p, CARRIER):
        p = p.parent
    return None if p is None or hasattr(p, SEAT) else getattr(p, _OWNER, None)


def placed_by_layout(handle) -> bool:
    """Whether a container slot or avoidance sets this handle's place in the scene,
    directly or through an owner. Placement is solved at build, so where the handle is
    drawn is not a function of node properties Python holds (a check that reads its
    transforms, or snapshots its points, cannot know it). A collection, which has no node
    of its own, is placed by layout when any of its members is."""
    from .owner import LayoutOwner

    if handle.node is None:
        return any(placed_by_layout(m) for m in handle._submobjects)
    h = handle
    while h is not None:
        if h.node.avoid is not None:
            return True
        h = owner_of(h)
        if isinstance(h, LayoutOwner):
            return True
    return False


class _Reading(threading.local):
    """What `steady` holds, for each thread its own: a scene may read from any."""

    trees: dict | None = None  # by `id` of the root container: (it, its core nodes, the result, the boxes by core node)
    groups: dict | None = None  # what `looking` holds, by `(id(handle), anchors)`: (`handle.MEMBERSHIP`, its groups, it)


reading = _Reading()


class steady:
    """While held, nothing that a layout is made of is edited (one read of a drawing, or one look at how a stack
    fits): each layout tree is described, and compared with what was last asked, at the first need, and not again
    for every one of its members (`layout.measure.solve`)."""

    __slots__ = ("outer",)

    def __enter__(self):
        self.outer = reading.trees
        if self.outer is None:
            reading.trees = {}

    def __exit__(self, *exc):
        reading.trees = self.outer


class looking(steady):
    """`steady`, for one asker who reads one object several ways in a row, as its width and its height, or two of its
    corners: what each handle in it is reduced to is worked out for the first of them (`placement._groups`)."""

    __slots__ = ("held",)

    def __enter__(self):
        super().__enter__()
        self.held = reading.groups
        if self.held is None:
            reading.groups = {}

    def __exit__(self, *exc):
        reading.groups = self.held
        super().__exit__()


def member_read(handle) -> None:
    """Asks each owner up the chain above `handle` whether its member may be read now
    (`Owner._member_read`), before the member's own geometry is evaluated; a read of an
    outline an edit before the timeline maps is refused (`typeset.refuse_bent_read`)."""
    from palladion.mobject.typeset import refuse_bent_read  # not a relative name, which costs more: every read asks

    refuse_bent_read(handle)
    h = handle
    while (o := owner_of(h)) is not None:
        o._member_read(h)
        h = o


HELD = [False]  # whether anything lies in a hand of a figure at some time of the film (`rig.holding`)
CHANGES: list = []  # who is told that something is about to be edited, or that a play begins: `[f()]` (`rig.holding.Lay`)
_WITHIN = [0]  # how many of `one_edit` this line is in


def about_to() -> None:
    """Something is about to be edited, or a play begins."""
    if not _WITHIN[0]:
        for told in CHANGES:
            told()


@contextlib.contextmanager
def one_edit():
    """What is said within is one edit, whose first is told and none after that: things stand there as half of it has them."""
    about_to()
    _WITHIN[0] += 1
    try:
        yield
    finally:
        _WITHIN[0] -= 1


def alone(handle) -> bool:
    """Whether nothing round it places it: no owner, and no hand."""
    return owner_of(handle) is None and not (HELD[0] and "_lent" in handle.__dict__)


def in_hand(node) -> Node | None:
    """The group in which figures' hands have `node` at some time of the film, or None: an owner that it lies in only as the film is compiled, and that
    stands as the hand does (`rig.holding.place`)."""
    of = vars(node).get("_lent") if HELD[0] else None
    return None if of is None or not of.hands else of.node


def _in_hand(h, groups: list) -> list:
    """Points of what is round `h` as a hand has them that holds it."""
    got = h.__dict__.get("_lent") if HELD[0] else None
    return groups if got is None else got.groups(groups)


def lies_in_hand(h) -> tuple | None:
    """`(R, p)`, how `h` is moved by this line of the script by a hand that has it at some time, from where its node has it: a copy leaves that, and its
    points have what the node said (`copying.copy_placed`). None where no hand ever has it."""
    got = h.__dict__.get("_lent") if in_hand(h.node) is not None else None
    if got is None or not got.hands:
        return None
    M = np.reshape(got.matrix_now(), (4, 4)).T
    return M[:3, :3], M[:3, 3]


def to_scene(handle, groups: list) -> list:
    """`handle`'s own point groups, in its owner's coordinates, mapped up the chain of
    owners above it to the scene's."""
    h, groups = handle, _in_hand(handle, groups)
    while (o := owner_of(h)) is not None:
        groups = _in_hand(o, o._member_groups(h, groups))
        h = o
    return groups


_PROBE = np.vstack([np.zeros(3), np.identity(3)])


def scene_affine(handle):
    """`(A, b)` with `x_scene = A x + b` for `handle`'s own coordinates (`b` may hold
    expressions), read through the same chain as every read; None when no owner holds it."""
    if alone(handle):
        return None
    (a, off), = to_scene(handle, [(_PROBE.copy(), (None, None, None))])
    return _affine(a, off)


def scene_edits(handle) -> list:
    """`scene_affine` as edits `(L, shift)` to make one after another on what leaves its owners: one, or where an owner
    turns or sizes what it draws by a value, that owner's size and turn each on its own, as another node can take
    them in."""
    from .frame import parts

    A, b = scene_affine(handle)
    if A.dtype != object:
        return [(A, b)]
    out, h, still = [], handle, [0.0, 0.0, 0.0]
    def by_hand(h) -> list:
        if not HELD[0] or "_lent" not in h.__dict__:
            return []
        (a, off), = _in_hand(h, [(_PROBE.copy(), (None, None, None))])
        return [_affine(a, off)]

    out = by_hand(h)
    while (o := owner_of(h)) is not None:
        (a, off), = o._member_groups(h, [(_PROBE.copy(), (None, None, None))])
        A, b = _affine(a, off)
        out = o._member_edits(h, out, [(L, still) for L in (parts(o.node) if A.dtype == object else [A])]) + [(np.identity(3), b)] + by_hand(o)
        h = o
    return out


def undone(edits: list) -> list:
    """The edits that take back `edits`."""
    from .frame import affine_vector, inverse
    from .values import fold

    return [(Li, affine_vector(Li, [fold(-c) for c in b], np.zeros(3))) for L, b in reversed(edits) for Li in [inverse(L)]]


def _affine(a, off):
    """`(A, b)` from the probe (`_PROBE`) mapped to `a`, with offset `off`."""
    from palladion.mobject.frame import Placed, add

    A = a.M if isinstance(a, Placed) else (a[1:] - a[0]).T
    return A, [a[0][i] if off[i] is None else add(off[i], a[0][i]) for i in range(3)]


def keeps_shape(handle) -> int:
    """1 where every owner above `handle` turns, sizes and moves what it draws and stretches none of it, -1 where they
    also mirror it in the picture, else 0."""
    from .frame import hand

    h, way = handle, 1
    while way and (h := owner_of(h)) is not None:
        way *= hand(h.node)
    return way


def embedding_affine(handle):
    """`(A, b)` with `x = A u + b` from `handle`'s own coordinates to those of its node's
    embedding, as the evaluator hands a warp its points (`captures.cpp`'s
    `embedding_frame`): the scene's (`scene_affine`); on an in-world card, the card's own,
    through the owners below the card alone. None when no owner maps it."""
    from .embed import _card_above

    card = None if handle.node is None else _card_above(handle.node)
    if card is None:
        return scene_affine(handle)
    groups, h = [(_PROBE.copy(), (None, None, None))], handle
    while (o := owner_of(h)) is not None and o.node is not card:
        groups = o._member_groups(h, groups)
        h = o
    if o is None:
        raise NotImplementedError(f"{handle!r} lies on the in-world card {card.type_name} {card.key or ''}".rstrip()
                                  + ", which no owner above it holds: a warp's coordinates there are the card's, "
                                  "and they are read through its owners")
    if h is handle:
        return None
    (a, off), = groups
    return _affine(a, off)


def scene_linear(handle):
    """The linear part of the chain above `handle` (each owner's `_member_linear`), or
    None when no owner holds it: what a vector needs, so a shift of a member of a layout
    still open moves it from its slot."""
    from palladion.mobject.frame import matmul3

    A, h = None, handle
    if HELD[0] and "_lent" in h.__dict__:
        (a, off), = _in_hand(h, [(_PROBE.copy(), (None, None, None))])
        A = _affine(a, off)[0]
    while (o := owner_of(h)) is not None:
        M = o._member_linear(h)
        A = M if A is None else matmul3(M, A)
        h = o
    return A


def _targets(h) -> list:
    """The handles whose own geometry places what `h` draws: a grouping owner keeps its
    node at the identity, so its members' coordinates are its parent's."""
    if h._owns_members() and not h.RIGID:
        return [t for m in held(h) for t in _targets(m)]
    return [h]


def is_item_group(owner) -> bool:
    """Whether `owner` is the group a layout container made over an item of it (`Owner.LAYS_OUT`)."""
    if not getattr(owner, "LAYS_OUT", False):
        return False
    from .owner import LayoutOwner

    return not isinstance(owner, LayoutOwner)


def item_group(handle):
    """The group a layout container made over `handle`, an item of it drawn with several nodes
    (`Owner.LAYS_OUT`), whose place in the layout is the item's; None for anything else."""
    for ref in list(handle._parents.values()):
        o = ref()
        if is_item_group(o) and any(m is handle for m in o._submobjects):
            return o
    return None


def item_group_above(handle):
    """The group a layout container made over the item `handle` is, or is wholly in; None where it is
    in none, and for a view."""
    from .handle import is_view
    from .owner import LayoutOwner

    if is_view(handle):
        return None
    if (group := item_group(handle)) is not None:
        return group
    found, stack = None, [handle]
    while stack:
        h = stack.pop()
        if h.node is None:
            stack += members_now(h)
            continue
        o = owner_of(h)
        while o is not None and not getattr(o, "LAYS_OUT", False):
            o = owner_of(o)
        if o is None or isinstance(o, LayoutOwner) or (found is not None and found is not o):
            return None
        found = o
    return found


def keeps_placed(h) -> bool:
    """Whether `h` was put where it was drawn as it joined what holds it now: the nearest owner
    above it that converts what joins it, or places it, `KEEPS_MEMBERS_PLACED`."""
    o = owner_of(h)
    while o is not None and not o.RIGID and not o.KEEPS_MEMBERS_PLACED:
        o = owner_of(o)
    return o is not None and o.KEEPS_MEMBERS_PLACED


def _placing_owner(h):
    """The nearest owner above `h` that places it: grouping owners hold no transform."""
    o = owner_of(h)
    while o is not None and not o.RIGID:
        o = owner_of(o)
    return o


def _placing(h) -> tuple:
    """`(owner, item)`: `h`'s placing owner (`_placing_owner`) and, when that is a layout
    container, the handle in `h`'s chain the container holds directly, whose slot places
    `h` (`h` itself, or the grouping owner `h` is under); None for any other owner."""
    from .owner import LayoutOwner

    child, o = h, owner_of(h)
    while o is not None and not o.RIGID:
        child, o = o, owner_of(o)
    return o, (child if isinstance(o, LayoutOwner) else None)


def _chain(h) -> tuple:
    """The owners above `h`, by identity, innermost first."""
    out = []
    while (h := owner_of(h)) is not None:
        out.append(id(h))
    return tuple(out)


def _layout_item(h):
    """The handle in `h`'s chain that the nearest layout container above it holds
    directly (through any owners), or None under no layout container."""
    from .owner import LayoutOwner

    child = h
    while (o := owner_of(child)) is not None:
        if isinstance(o, LayoutOwner):
            return child
        child = o
    return None


def _frames(collection) -> dict:
    """The frames a piece added to `collection` may land in, read before the add: for each
    owner the collection is a member of, directly or through other handles (`_parents`,
    each handle walked once), `id(owner) -> (chain, affine, error)`, where `affine` maps
    the owner's members' coordinates to the scene, through each layout slot above it as it
    reads now, or `error` is what reading it raised, and `chain` is `_chain(owner)`. An
    owner's member map does not depend on the member (`Owner._member_groups`), save a
    layout container's, which has none here: what it holds directly is an item with a
    slot of its own."""
    from .owner import LayoutOwner

    out, seen, stack = {}, set(), [collection]
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        stack.extend(p for ref in h._parents.values() if (p := ref()) is not None)
        if h.node is None or not h._owns_members() or isinstance(h, LayoutOwner):
            continue
        try:
            (a, off), = to_scene(h, h._member_groups(None, [(_PROBE.copy(), (None, None, None))]))
            out[id(h)] = (_chain(h), _affine(a, off), None)
        except Exception as e:
            out[id(h)] = (_chain(h), None, e)
    return out


def add_as_drawn(collection, *mobjects):
    """`collection.add(*mobjects)`, keeping each added piece where it reads in the scene
    now, whatever owner it lands under: for a piece built from scene reads (a highlighted
    cell, a replaced label). A plain add into an in-world plane places in the plane's
    frame; this maps each handle whose owner changed by the inverse of its new owners'
    affine composed with its old. An owner that `KEEPS_MEMBERS_PLACED` converts in its own
    hook and is left to. The new owners' affine is read before the add, whole (`_frames`):
    a piece that lands in an item a layout container already lays out (a table or brace
    label a `Flex` holds), under grouping or rigid owners, is mapped through that item's
    slot as it was, since the add changes the item's extent, which may move the slot, and
    the piece was built against the slot the item had. Refused where the map has no form
    (a collapsed or varying owner chain; a piece that would be a layout container's own
    item, whose slot does not exist yet; a layout's own item moving into another item,
    whose drawn geometry may change with the move; an owner the add makes or moves) or its
    result does (a piece drawn flat off its in-world plane, a node transform that cannot
    hold it); a refusal leaves the scene graph, every piece, and every handle in the trees
    they are in exactly as they were, reads before the add included."""
    from collections.abc import Iterable

    from .collection import VDict
    from .embed import _card_above, refuse_off_plane
    from .handle import Mobject
    from .owner import LayoutOwner
    from .values import as_point, fold, is_expr

    if isinstance(collection, VDict):  # its add takes a mapping or (key, value) pairs: the values are added
        args = [dict(m) for m in mobjects]
        pieces = [v for m in args for v in m.values() if isinstance(v, Mobject)]
    else:  # a list among the pieces is taken as the collection's add takes it (VGroup's flattens one)
        args = [m if isinstance(m, Mobject) or not isinstance(m, Iterable) else list(m) for m in mobjects]
        pieces = [x for m in args for x in (m if isinstance(m, list) else [m]) if isinstance(x, Mobject)]
    family = [h for h in reachable(pieces) if h.node is not None]
    cards = {id(h): _card_above(h.node) for h in family}
    handles = [t for h in family for t in _targets(h)]
    handles = list({id(h): h for h in handles}.values())
    undo = _Undo(collection, pieces)  # before any read: a read may settle what was pending (a typeset's centring)
    moved = {id(h) for h in reachable(pieces)}
    try:
        before = {}
        for h in handles:
            try:  # read only if its placing owner changes: a layout's item may not be read now
                old, err = scene_affine(h), None
            except Exception as e:
                old, err = None, e
            before[id(h)] = (_placing(h), old, err, keeps_placed(h))
        frames = _frames(collection)  # before the add, which may move a slot in them
        collection.add(*args)
        edits = []
        for h in handles:
            (old_owner, old_item), old, err, kept = before[id(h)]
            new_owner, new_item = _placing(h)
            if new_owner is old_owner and new_item is old_item:
                continue
            if kept or keeps_placed(h):  # the hook converts (#62)
                continue
            if old_item is h and _layout_item(h) not in (None, h):
                raise TypeError(f"add_as_drawn: {h!r} is an item of a layout container, and would be drawn inside "
                                "another item it lays out, where what it draws may differ (a text is centred on its "
                                "ink there): take it out of the container first (`remove`), place it, and add it "
                                "then, or add a copy built where it should be drawn")
            o = owner_of(h)
            while o is not None and id(o) not in frames and not o.RIGID and id(o) in moved:
                o = owner_of(o)  # a grouping owner among the pieces comes with them: it holds no transform
            if isinstance(o, LayoutOwner):
                raise TypeError(f"add_as_drawn: {h!r} would be an item of a layout container of its own, whose "
                                "slot is solved at build: add it to a collection outside the layout, or to one "
                                "the container already lays out as one item")
            if err is not None:
                raise err
            new = None
            if o is not None:
                got = frames.get(id(o))
                if got is None or got[0] != _chain(o):
                    raise TypeError(f"add_as_drawn: {h!r} would be drawn under {o!r}, which the add makes or moves, "
                                    "so where it draws had no reading before the add: add it with add() and place it "
                                    "after")
                _, new, new_err = got
                if new_err is not None:
                    raise new_err
            S, s = old if old is not None else (np.identity(3), [0.0, 0.0, 0.0])
            D, d = new if new is not None else (np.identity(3), [0.0, 0.0, 0.0])
            off = [fold(v) for v in (*s, *d, *S.flat, *D.flat)]
            if any(is_expr(v) for v in off):
                raise ValueError(f"add_as_drawn: the owners above {h!r} place, turn or size it by a value that varies; its "
                                 "place in their frame has no number: make it before the value is given to them "
                                 "(`rotate(value)`, `shift(value)`), or build it in their frame and add it with add()")
            sv = np.linalg.svd(D, compute_uv=False)
            if not sv[0] > 0 or sv[-1] <= 1e-12 * sv[0]:
                raise ValueError(f"add_as_drawn: an owner above {h!r} is collapsed (a zero scale): nothing maps back "
                                 "into its frame")
            Di = np.linalg.inv(D)
            edits.append((h, Di @ S, Di @ (np.array(off[:3], float) - np.array(off[3:6], float))))
        for h, L, t in edits:
            if not np.array_equal(L, np.identity(3)):
                h._affine_own(lambda p, L=L: p @ L.T, L, np.zeros(3))
            if np.any(t != 0):
                h._shift_own(as_point(t))
        # The result, as the hand-over will check it: what was mapped, and all the pieces
        # hold that a new plane now draws.
        checked = [h for h, _, _ in edits] + [h for h in family if _card_above(h.node) is not cards[id(h)]]
        for h in {id(h): h for h in checked}.values():
            try:
                refuse_off_plane(h)
            except ValueError as e:
                raise ValueError(f"add_as_drawn: {e}") from None
    except BaseException:
        undo.restore()
        raise
    return collection


class _Undo:
    """What an add, the reads before it and the conversions after it may change, kept to
    put back: the state of each handle at or above the collection and in the pieces'
    families (the handles whose members they are, as `follow` walks them), whole; what a
    read may settle (`Mobject._READ_SETTLED`, a typeset's centring) on each handle in the
    layout trees above them, since a slot's read measures its whole tree, found by a walk
    that resolves nothing and put back in place; and each node in the trees their nodes
    are in (parent, children, properties)."""

    _ABSENT = object()

    def __init__(self, collection, pieces) -> None:
        from .owner import LayoutOwner

        handles, stack = {}, [collection, *reachable(pieces), *reachable([collection])]
        while stack:  # the handles whose members the collection is, as `follow` walks them
            h = stack.pop()
            if id(h) not in handles:
                handles[id(h)] = h
                stack.extend(p for ref in h._parents.values() if (p := ref()) is not None)
        self.handles = [(h, {k: _kept(v) for k, v in vars(h).items() if k != "_members_view"})
                        for h in handles.values()]
        # The walk's own visited set: a handle the whole snapshot holds is still walked through.
        stack = [h for h in handles.values() if isinstance(h, LayoutOwner)]
        settled, seen = [], {id(h) for h in stack}
        while stack:  # a layout tree's handles, through what each places, none resolved (a lazy one holds none)
            h = stack.pop()
            stack.extend(m for m in ([] if h.__dict__.get("_lazy") else h._placed_members()) if id(m) not in seen
                         and not seen.add(id(m)))
            if h._READ_SETTLED and id(h) not in handles:
                settled.append((h, {k: h.__dict__.get(k, self._ABSENT) for k in h._READ_SETTLED}))
        self.settled = settled
        tops = {id(t): t for h in handles.values() if h.node is not None for t in [_top(h.node)]}
        nodes, stack = [], list(tops.values())
        while stack:
            n = stack.pop()
            nodes.append(n)
            stack.extend(n.children)
        self.nodes = [(n, type(n), list(n.children), dict(n._props), dict(vars(n))) for n in nodes]

    def restore(self) -> None:
        for n, kind, children, props, state in self.nodes:
            n.__class__ = kind  # a path given points that follow values is another (`VMobject._follow_values`)
            n.__dict__.update(state)  # its parent, and what was reassigned since
            n.children[:] = children  # what was edited in place
            n._props.clear()
            n._props.update(props)
        for h, state in self.handles:
            view = h.__dict__.get("_members_view")
            h.__dict__.clear()  # what a conversion set (a typeset's centring) goes too
            h.__dict__.update(state)
            if view is not None:
                h._members_view = view
                h._sync_members_view()
        for h, state in self.settled:
            for k, v in state.items():
                if v is self._ABSENT:
                    h.__dict__.pop(k, None)
                else:
                    h.__dict__[k] = v


def _kept(v):
    """`v` apart from later in-place edits: an array, list or dict is copied (shallowly)."""
    if isinstance(v, np.ndarray):
        return v.copy()
    if type(v) in (list, dict):
        return type(v)(v)
    return v


def linked(parent, members: list) -> bool:
    """Whether each of `members`, those `parent` has, names it among its parents: all do, or none (a collection
    the SDK made of handles that are another's, `collection.projection`)."""
    ref = members[-1]._parents.get(id(parent)) if members else None
    return not members or ref is not None and ref() is parent


def link(parent, old: list, new: list) -> None:
    """Records `parent` among the parents of its new members and drops it from the
    members it no longer has."""
    if new[:len(old)] == old and linked(parent, old):  # what joins comes last
        ref = weakref.ref(parent)
        for m in new[len(old):]:
            m._parents[id(parent)] = ref
        in_frame.joined(parent, new)
        return
    keep = {id(m) for m in new}
    for m in old:
        if id(m) not in keep:
            m._parents.pop(id(parent), None)
    for m in new:
        m._parents[id(parent)] = weakref.ref(parent)
    in_frame.joined(parent, new)


def follow(handle) -> None:
    """Settles every owner at or above `handle` (through the handles whose members it
    is), after its members changed."""
    found, seen, stack = [], set(), [handle]
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        if h._owns_members():
            found.append(h)
        for ref in list(h._parents.values()):
            p = ref()
            if p is not None and any(m is h for m in (*p._submobjects, *p._placed_members())):
                stack.append(p)
    if found:
        settle(found, what=type(handle).__name__)


def _label(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _holder(n: Node, p: Node) -> tuple[str, Node]:
    """What holds `n`, a child of `p`, in words, and the node to name for it: the layout, where `p` is
    the group a layout made over one of its items."""
    if is_item_group(getattr(p, _OWNER, None)) and p.parent is not None:
        return f"{_label(n)} is in {_label(p)}, an item of {_label(p.parent)}", p.parent
    return f"{_label(n)} is a member of {_label(p)}", p


def _is_root(n: Node | None) -> bool:
    return n is not None and n.parent is None and n.type_name == "Scene"


def _top(n: Node) -> Node:
    while n.parent is not None:
        n = n.parent
    return n


def members_now(handle) -> list:
    """The members `handle` holds now, without declaring or resolving anything: a lazy
    equation answers what was added to it (its glyphs once declared), a lazy selection
    answers none. `submobjects`, indexing, `len` and iteration may declare (an equation
    asks its typeset provider there); this never does."""
    if handle.__dict__.get("_lazy"):
        return []
    return list(handle._submobjects)  # the kernel's list (a resolved selection's own, read without resolving)


def reachable(handles) -> list:
    """The handles `handles` reach through what each places (`_placed_members`: its
    members, unless a container places a compound collection under an owner of its own),
    owners' members included."""
    out, seen = [], set()
    stack = list(handles)[::-1]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        out.append(m)
        stack.extend(m._placed_members()[::-1])
    return out


def _resolve(reach: list, what: str):
    """Who holds what among the owners `reach` holds: each owner's claims (its members'
    family nodes), and each claimed node's owner, the innermost claimant. Refuses
    owners that hold one another and a node two unrelated owners claim."""
    from palladion.mobject.handle import family_nodes

    owners = {id(h.node): h for h in reach if h._owns_members()}
    claims: dict[int, list[Node]] = {}
    claimants: dict[int, list[int]] = {}
    nodes: dict[int, Node] = {}
    for oid, h in owners.items():
        lst = family_nodes(h._placed_members(), type(h).__name__)
        claims[oid] = lst
        for n in lst:
            nodes[id(n)] = n
            claimants.setdefault(id(n), []).append(oid)

    # Which owners each owner holds, through the owner nodes it claims.
    holds: dict[int, set[int]] = {}
    for oid in owners:
        seen, stack = set(), [oid]
        while stack:
            for n in claims[stack.pop()]:
                if id(n) in owners and id(n) not in seen:
                    seen.add(id(n))
                    stack.append(id(n))
        if oid in seen:
            raise ValueError(f"{what}: {_label(owners[oid].node)} would hold itself: owners that hold one another "
                             "make a cycle")
        holds[oid] = seen

    parent: dict[int, int] = {}  # a claimed node's owner, the innermost claimant
    for nid, cs in claimants.items():
        cs = list(dict.fromkeys(cs))
        inner = [c for c in cs if all(c == d or c in holds[d] for d in cs)]
        if not inner:
            a, b = (owners[c].node for c in cs[:2])
            raise ValueError(f"{what}: {_label(nodes[nid])} is a member of both {_label(a)} and {_label(b)}, and "
                             "neither holds the other: a node has one owner")
        parent[nid] = inner[0]
    return owners, claims, parent, nodes


def held(owner) -> list:
    """The handles whose nodes `owner`'s node holds directly, by the rule `settle` places
    them with (a node shared with an owner among its members is that owner's), in paint
    order. An owner's geometry is theirs, so what it reads is what it draws."""
    reach = reachable([owner])
    _, _, parent, _ = _resolve(reach, type(owner).__name__)
    oid = id(owner.node)
    by_node: dict[int, object] = {}
    for h in reach:
        if h.node is not None and parent.get(id(h.node)) == oid:
            by_node.setdefault(id(h.node), h)
    from palladion.mobject.handle import family_nodes

    return [by_node[id(n)] for n in family_nodes(owner._placed_members(), type(owner).__name__) if id(n) in by_node]


def last_held(owner) -> list:
    """The handles `owner`'s node held directly at its last settlement, in its children's
    order (no walk of the members as they stand now): what an owner's `_members_moving`
    compares against."""
    return [h for _, h in getattr(owner, "_held_handles", {}).values() if h is not None]


def drawn_through(owner) -> frozenset:
    """The ids of the handles reachable from `owner` whose nodes a rigid owner below it
    holds, by the rule `settle` places them with: geometry a walk of `owner`'s family
    reads through that rigid owner only."""
    reach = reachable([owner])
    owners, _, parent, _ = _resolve(reach, type(owner).__name__)
    top = id(owner.node)
    out = set()
    for h in reach:
        if h.node is None:
            continue
        p = parent.get(id(h.node))
        while p is not None and p != top:
            if owners[p].RIGID:
                out.add(id(h))
                break
            p = parent.get(p)
    return frozenset(out)


def _first(reach_by_node: dict, n: Node, owner):
    """The handle standing for `n`: the first one the settlement reached, else the one
    `owner` recorded at the last settlement that placed it."""
    h = reach_by_node.get(id(n))  # never a handle's truth: it is its length, which may declare it
    if h is not None:
        return h
    held = getattr(owner, "_held_handles", {}).get(id(n))
    return None if held is None else held[1]


def _tell_owners(owners: dict, new_children: dict, proposed: dict, reach_by_node: dict) -> None:
    """Asks each owner whose set of direct children changes (`Owner._members_moving`),
    outermost first, while every link is still the old tree's. A hook may refuse by
    raising: the hooks already run are undone, in reverse, and nothing changes."""
    def depth(oid: int) -> int:
        d, n = 0, owners[oid].node
        while (n := proposed.get(id(n), n.parent)) is not None:
            d += 1
        return d

    def owner_at(n: Node | None):
        return None if n is None else getattr(n, _OWNER, None)

    undos = []
    try:
        for oid in sorted(owners, key=depth):
            h = owners[oid]
            old = {id(c): c for c in h.node.children if c.parent is h.node}
            new = {id(n): n for n in new_children[oid]}
            entering = [(_first(reach_by_node, n, h), owner_at(n.parent)) for k, n in new.items() if k not in old]
            leaving = [(_first(reach_by_node, c, h), owner_at(proposed.get(k))) for k, c in old.items()
                       if k not in new]
            entering = [(m, o) for m, o in entering if m is not None]
            leaving = [(m, o) for m, o in leaving if m is not None]
            if entering or leaving:
                undo = h._members_moving(entering, leaving)
                if undo is not None:
                    undos.append(undo)
    except BaseException:
        for undo in reversed(undos):
            undo()
        raise


def _alone(what: str) -> str:
    if not what.lower().startswith("scene.add"):
        return ""
    return "; to show one member of it alone, add it in the timeline, scene.play(P.Add(member))"


def followed(handle) -> bool:
    """Whether `Mobject._set_members` hears of every change of what `handle` places: it places its own list of
    members, not one that is computed or read on demand."""
    cls = type(handle)
    known = _FOLLOWED.get(cls)
    if known is None:
        from .handle import Mobject

        known = _FOLLOWED[cls] = cls._placed_members is Mobject._placed_members and not hasattr(cls, "_submobjects")
    return known


_FOLLOWED: dict = {}


def settle(handles, *, root: Node | None = None, placed: frozenset = frozenset(), also=(), what: str,
           beside: bool = False, reached: list | None = None) -> set:
    """Places the nodes `handles` (and `also`, reached for their owners only) stand for:
    each owner's members under its node, and with `root`, the rest of `handles`' family
    nodes under it (`placed` are the root's children an earlier settlement put there).
    Raises before changing anything; returns the root's children it placed. `reached` is given
    the handles it walked. `beside`: nothing `handles` reach is on the root or shared with what is, so
    what the root holds is not looked at."""
    from .handle import family_nodes

    reach = reachable(list(handles) + list(also))
    if reached is not None:
        reached.extend(reach)
    owners, claims, parent, nodes = _resolve(reach, what)
    reach_by_node: dict[int, object] = {}
    for h in reach:
        if h.node is not None:
            reach_by_node.setdefault(id(h.node), h)

    def owner_of(nid: int) -> Node:
        return owners[parent[nid]].node

    def check_current(n: Node, claimant: Node | None) -> None:
        """Whether `n` may leave what it is under now for `claimant` (None: the root)."""
        p = n.parent
        if p is None or id(p) in owners or p is root:
            return
        held_by, whole = _holder(n, p)
        if _is_root(p):
            if claimant is not None and root is None and _top(claimant) is p:
                return  # an owner on that scene takes it
            if root is not None:
                raise ValueError(f"{what}: {_label(n)} is on another scene")
            raise ValueError(f"{what}: {_label(n)} is on a scene already (scene.add): give it to the "
                             f"{claimant.type_name} before adding the {claimant.type_name} to the scene")
        raise ValueError(f"{what}: {held_by}, which is not added with it: add the "
                         f"{whole.type_name} instead, or remove the member from it first{_alone(what)}")

    for nid in parent:
        check_current(nodes[nid], owner_of(nid))

    on_root: list[Node] = []
    if root is not None:
        claimed_by_root = family_nodes(handles, what)
        top_level = {id(n) for n in claimed_by_root if id(n) not in parent}
        for n in claimed_by_root:
            if id(n) in parent:
                o = n
                while id(o) in parent or id(o) not in top_level and getattr(o, _OWNER, None) is not None and o.parent is not None:
                    o = owner_of(id(o)) if id(o) in parent else o.parent  # what goes along with a solid (`cuts.Holder`)
                if id(o) not in top_level:
                    held_by, whole = _holder(n, owner_of(id(n)))
                    raise ValueError(f"{what}: {held_by}, which is not added with it: "
                                     f"add the {whole.type_name} instead, or remove the member from it first{_alone(what)}")
                continue
            check_current(n, None)
            on_root.append(n)

    # The proposed tree has no cycle (through links that stay as they are).
    proposed = {nid: owner_of(nid) for nid in parent}
    proposed.update({id(n): root for n in on_root})
    for start in list(owners.values()):
        n, seen = start.node, set()
        while n is not None:
            if id(n) in seen:
                raise ValueError(f"{what}: placing {_label(start.node)} would make a cycle")
            seen.add(id(n))
            if id(n) in proposed:
                n = proposed[id(n)]
            elif n.parent is not None and id(n.parent) in owners:
                n = None  # detached: no owner it reaches claims it any more
            else:
                n = n.parent

    new_children = {oid: [n for n in claims[oid] if parent[id(n)] == oid] for oid in owners}
    _tell_owners(owners, new_children, proposed, reach_by_node)

    # Apply: detach what moves or leaves, then attach.
    by_id = {**nodes, **{id(n): n for n in on_root}}
    for oid, h in owners.items():
        # What a play draws under an object is no member, so no handle claims it: it stays (a text beside it may
        # declare its glyphs only when a later play asks for them, which settles the whole group again).
        new_children[oid] += [c for c in h.node.children if vars(c).get("_of_a_play") and c.parent is h.node]
        keep = {id(n) for n in new_children[oid]}
        for c in h.node.children:
            if id(c) not in keep and c.parent is h.node:
                c.parent = None
    for nid in proposed:
        n = by_id[nid]
        p = n.parent
        if p is not None and id(p) not in owners and p is not proposed[nid]:
            p.children[:] = [c for c in p.children if c is not n]  # leaving a scene's root
            n.parent = None
    for oid, h in owners.items():
        h.node.children[:] = new_children[oid]
        for n in new_children[oid]:
            n.parent = h.node
        # (node, handle) by the node's id: the node itself rides along, so a copy or a load
        # re-keys the record by the nodes it now holds.
        h._held_handles = {id(n): (n, _first(reach_by_node, n, h)) for n in new_children[oid] if id(n) in parent}
    if root is None:
        return set()
    keep = {id(n) for n in on_root}
    if beside:
        for n in on_root:
            n.parent = root
        root.children.extend(on_root)
        return keep
    managed = set(placed) | keep
    for c in root.children:
        if id(c) in managed and id(c) not in keep and c.parent is root:
            c.parent = None
    others = [c for c in root.children if id(c) not in managed and c.parent is root]
    for n in on_root:
        n.parent = root
    root.children[:] = others + on_root
    return keep


__all__ = ["settle", "members_now", "reachable", "held", "last_held", "add_as_drawn", "drawn_through", "register_owner", "owner_of", "placed_by_layout", "member_read", "to_scene", "scene_affine",
           "scene_linear", "link", "follow"]
